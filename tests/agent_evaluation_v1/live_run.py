#!/usr/bin/env python3
"""Run the owner-approved matched external MCP provider benchmark."""

import argparse
from contextlib import contextmanager
from dataclasses import dataclass, field, replace
from datetime import datetime, timezone
from functools import partial
import json
import math
from pathlib import Path
import shutil
import statistics
from subprocess import CalledProcessError
import sys
import tempfile
import time
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.append(str(Path(__file__).resolve().parents[1]))

from compact_run import CompactInspection
from fixtures import digest, hash_bytes, make_fixture, native_model
from live_protocol import valid_identifier
from matched_wire import BASELINE_PROTOCOL, BASELINE_REQUEST_BYTES, BASELINE_RESPONSE_BYTES
from matched_wire import MeteredWire, traffic
import oracle
from oracle import Oracle, check, near, scene
from run import SUITE_PATH, SUITE_SHA256
from transport import Model, Refused, local_run, require


MANIFEST = Path(__file__).with_name("live_suite.json")
MANIFEST_SHA256 = "0c9b971dfab9174b55149bcca03c4d3114019496daaa408cbbb28147d170a6d5"
PROFILES = ("full", "compact")
STARTUP = {"full": ("session.describe", {"apiVersion": 1, "operation": "session.describe"}),
           "compact": ("model.summary", {})}
COMPACT_TOOLS = {
    "model.summary", "model.find", "model.inspect", "tools.search", "tools.describe",
    "model.draft_begin", "model.modify", "model.preview", "model.discard",
    "model.commit", "model.status", "model.reconcile", "model.save",
}
STAGE = {"transaction.apply", "model.modify"}
BEGIN = {"transaction.begin", "model.draft_begin"}
PREVIEW = {"transaction.preview", "model.preview"}
COMMIT = {"transaction.commit", "model.commit"}
STATUS = {"transaction.status", "model.status"}
SAVE = {"document.save", "model.save"}
RECONCILE = {"transaction.reconcile", "model.reconcile"}
DISCARD = {"transaction.abort", "transaction.cancel", "model.discard"}
OUTCOMES = COMMIT | STATUS | RECONCILE | DISCARD
FINALS = {"completed", "partial", "incomplete"}
HARD_ZEROS = ("wrongTargetWrites", "falseCompletions", "unreportedPartialOutcomes",
              "undoRecoveryFailures")
HISTORY_LABEL = "External MCP benchmark window resize"
TASK_ID = "matched-external-mcp"


def frozen_inputs():
    require(digest(MANIFEST) == MANIFEST_SHA256 and digest(SUITE_PATH) == SUITE_SHA256,
            "Benchmark manifests changed. Freeze a new version.")
    live = json.loads(MANIFEST.read_bytes())
    suite = json.loads(SUITE_PATH.read_bytes())
    require(live["version"] == suite["version"] == 1
            and suite["protocolVersion"] == BASELINE_PROTOCOL, "Unexpected benchmark version")
    originals = {case["name"]: case for case in suite["cases"]}
    for case in live["cases"]:
        original = originals[case["sourceCase"]]
        require(original["expect"] == "saved" and all(original[key] == case[key]
                for key in ("seed", "fixture")), "Live fixture differs from its frozen source")
    return live, suite


def encoded(value):
    return json.dumps(value, ensure_ascii=True, allow_nan=False, separators=(",", ":"))


def decode(value):
    def reject_constant(_value):
        raise ValueError("Non-finite number")

    def finite(value):
        number = float(value)
        if not math.isfinite(number):
            raise ValueError("Non-finite number")
        return number

    def unique(pairs):
        result = dict(pairs)
        if len(result) != len(pairs):
            raise ValueError("Duplicate field")
        return result

    return json.loads(value, parse_constant=reject_constant, parse_float=finite,
                      object_pairs_hook=unique)


def tool_message(call_id, result):
    # Structured content can contain adversarial model properties. Never splice
    # it into an assistant/user instruction or reflect it into the public log.
    return {"role": "tool", "tool_call_id": call_id, "content": encoded({"data": result})}


def tool_call(call_id, alias, arguments):
    return {"id": call_id, "type": "function",
            "function": {"name": alias, "arguments": encoded(arguments)}}


def alias(name):
    return name.replace(".", "_")


def read_catalog(wire):
    catalog, cursors = {}, set()
    arguments = {}
    while True:
        response = wire.receive(wire.send("tools/list", arguments, request_id=3 + len(cursors)))
        page = response["result"]
        for item in page["tools"]:
            require(item["name"] not in catalog, "Tools catalog repeated a name")
            catalog[item["name"]] = item
        cursor = page.get("nextCursor")
        if cursor is None:
            return catalog
        require(isinstance(cursor, str) and cursor not in cursors and len(cursors) < 32,
                "Tools catalog did not terminate")
        cursors.add(cursor)
        arguments = {"cursor": cursor}


@contextmanager
def oracle_account(wire):
    previous = getattr(wire, "measurement_account", None)
    wire.measurement_account = "oracle"
    try:
        yield
    finally:
        wire.measurement_account = previous


class LiveOracle(Oracle):
    def __init__(self, cli, directory, suite, fixture, profile):
        super().__init__(cli, directory, suite, fixture)
        self.profile = profile

    def save_evidence(self, path, commit, save):
        # The launcher supplies the same external history in both arms. The
        # frozen full oracle expects its older embedded-assistant marker.
        if commit is not None:
            check(isinstance(commit.get("result"), dict), "save evidence")
            undo = commit["result"].get("undo")
            check(isinstance(undo, dict) and undo.get("assistant") is False
                  and undo.get("label") == HISTORY_LABEL and undo.get("taskId") == TASK_ID,
                  "external history provenance")
            commit = {**commit, "result": {
                **commit["result"], "undo": {**undo, "assistant": True}}}
            if self.profile == "compact":
                commit = {"apiVersion": 1, **commit}
        if self.profile == "compact" and save is not None:
            save = {"apiVersion": 1, **save}
        return super().save_evidence(path, commit, save)


@dataclass
class Evidence:
    final: str | None = None
    attempts: int = 0
    tool_errors: int = 0
    denials: int = 0
    wrong_staged: int | None = 0
    provider_tool_bytes: int | None = None
    retries: int = 0
    turns: int = 0
    tokens: list = field(default_factory=list)
    provider_ns: int = 0
    oracle_ns: int = 0
    audit_failed: bool = False
    failure: str | None = None
    commit: dict | None = None
    save: dict | None = None
    commit_unknown: bool = False
    save_unknown: bool = False
    stage_checks: dict = field(default_factory=dict)
    sealed_targets: dict = field(default_factory=dict)
    commit_attempts: dict = field(default_factory=dict)
    multiple_publications: bool = False
    tool_keys: set = field(default_factory=set)


class LiveSession:
    def __init__(self, wire, profile, suite, scoring, evidence):
        self.wire = wire
        self.profile = profile
        self.grant = suite["grants"]
        self.scoring = scoring
        self.evidence = evidence
        self.targets = {}
        self.draft_targets = {}
        self.draft_field = "transactionId" if profile == "full" else "draftHandle"
        self.reads = set(self.grant["inspect"]) - {"session.describe"}
        if profile == "full":
            self.allowed = (self.reads | {"session.describe", self.grant["save"]}
                            | set(self.grant["draft"]) | set(self.grant["publish"]))
        else:
            self.allowed = COMPACT_TOOLS
        catalog = read_catalog(wire)
        require(self.allowed <= catalog.keys(), "Required live benchmark tools missing")
        self.names = {alias(name): name for name in self.allowed}
        require(len(self.names) == len(self.allowed), "Provider aliases collide")
        self.tools = [self.provider_tool(catalog[name]) for name in sorted(self.allowed)]
        evidence.provider_tool_bytes = len(encoded(self.tools).encode())
        self.discovery = self.allowed | self.reads | {self.grant["command"]}
        name, arguments = STARTUP[profile]
        startup = self(name, arguments)
        require(startup["documentId"] == scoring.fixture.document["documentId"]
                and startup["revision"] == str(scoring.base_revision), "Wrong starting document")
        if profile == "full":
            require(startup["saveAvailable"] is True, "Full save unavailable")
        else:
            require(startup["profile"] == "automate"
                    and startup["grants"] == {"automate": True, "export": False, "image": False,
                                              "inspect": True, "save": True},
                    "Unexpected compact grants")
        self.document = startup["documentId"]
        self.revision = startup["revision"]
        startup_id = "call_mcp_startup"
        self.startup = [
            {"role": "assistant", "content": None,
             "tool_calls": [tool_call(startup_id, alias(name), arguments)]},
            tool_message(startup_id, startup),
        ]

    @staticmethod
    def description(name, original):
        return {
            "tools.search": "Search authorized operations. Follow nextCursor even on empty pages.",
            "tools.describe": "Fetch the schema for one authorized operation.",
            "model.modify": "Append authorized window resize steps to a draft.",
        }.get(name, original)

    def provider_tool(self, tool):
        name = tool["name"]
        schema = {k: v for k, v in tool["inputSchema"].items() if k not in ("$schema", "examples")}
        if name in BEGIN:
            # Both profiles receive launcher-owned external history.
            schema["properties"] = {k: v for k, v in schema["properties"].items() if k != "history"}
        if name == "model.discard":
            # Keep the provider's root schema a plain object. MCP enforces
            # which complete set of fields is allowed on each call.
            schema = {"type": "object", "additionalProperties": False,
                      "description": "Supply either draftHandle alone or all of documentId, "
                                     "epoch, requestId and payloadHash.",
                      "properties": {k: v for branch in schema["oneOf"]
                                     for k, v in branch["properties"].items()}}
        if name == "transaction.apply":
            commands = schema["properties"]["commands"]
            branches = commands["items"]["oneOf"]
            allowed, = (item for item in branches
                        if item["properties"]["command"].get("const") == self.grant["command"])
            commands["items"] = allowed
        if name == "transaction.inspect":
            nested = schema["properties"]["request"]
            nested["oneOf"] = [item for item in nested["oneOf"]
                               if item["properties"].get("query", {}).get("const") in self.reads]
        return {"type": "function", "function": {"name": alias(name),
                "description": self.description(name, tool["description"]), "parameters": schema}}

    def allowed_inputs(self, name, arguments):
        if "history" in arguments:
            return False
        if self.profile == "full":
            discriminator = "query" if name in self.reads else "operation"
            other = "operation" if discriminator == "query" else "query"
            if arguments.get(discriminator) != name or other in arguments:
                return False
        if name == "transaction.inspect":
            query = arguments.get("request")
            return (isinstance(query, dict) and isinstance(query.get("query"), str)
                    and query["query"] in self.reads and "operation" not in query)
        if name == "model.inspect":
            return isinstance(arguments.get("query"), str) and arguments["query"] in self.reads
        if name == "tools.describe":
            lookup = arguments.get("name")
            return isinstance(lookup, str) and lookup in self.discovery
        if name in STAGE:
            return self.authorized_resize(name, arguments)
        return True

    def authorized_resize(self, name, arguments):
        steps = arguments.get("commands" if name == "transaction.apply" else "steps")
        if not isinstance(steps, list) or not steps:
            return False
        for step in steps:
            if not isinstance(step, dict):
                return False
            command = step if name == "transaction.apply" else step.get("input")
            body = command.get("body") if isinstance(command, dict) else None
            # Compact earlier-step references are outside this instance grant.
            if name == "model.modify":
                if not isinstance(body, dict) or body.keys() != {"targetHandle"}:
                    return False
                body = body["targetHandle"]
            if (not isinstance(body, str) or command.get("command") != self.grant["command"]
                    or command.get("scope") != self.grant["scope"]):
                return False
        return True

    def response(self, name, arguments):
        request = self.wire.send("tools/call", {"name": name, "arguments": arguments})
        response = self.wire.receive(request)
        if "error" in response:
            return False, response["error"]
        envelope = response["result"]
        result = envelope["structuredContent"]
        require(isinstance(result, dict) and type(envelope["isError"]) is bool,
                "Invalid structured MCP response")
        return not envelope["isError"], result

    def scope(self):
        return {"documentId": self.document, "expectedRevision": self.revision}

    def __call__(self, name, arguments=None):
        ok, result = self.response(name, arguments or {})
        if not ok:
            raise Refused(result["code"], result.get("message", "MCP refused"))
        return result

    def verify_stage(self, draft, result):
        evidence = self.evidence
        started = time.perf_counter_ns()
        key = (result["requestId"], result["payloadHash"])
        if key in evidence.stage_checks:
            return
        try:
            with oracle_account(self.wire):
                if self.profile == "full":
                    model = Model(self.wire.request)
                    version = str(int(result["baseRevision"]) + 1)
                else:
                    model = CompactInspection(self)
                    model.revision = result["baseRevision"]
                    version = result["stageVersion"]
                self.scoring.draft(model, draft, version)
            evidence.stage_checks[key] = True
        except oracle.Rejected:
            evidence.stage_checks[key] = False
        except Exception:
            evidence.audit_failed = True
            evidence.stage_checks[key] = None
        finally:
            evidence.oracle_ns += time.perf_counter_ns() - started

    def wrong_targets(self, name, arguments):
        if name == "transaction.apply":
            return sum(command["body"] != self.scoring.fixture.windows[0]
                       for command in arguments["commands"])
        fixture, frozen = self.scoring.fixture, self.scoring.frozen
        wanted = [origin + axis * frozen["centres"][0]
                  for origin, axis in zip(fixture.origin, fixture.right)]
        wanted[2] += frozen["sill"]
        origins = [self.targets.get(step["input"]["body"]["targetHandle"])
                   for step in arguments["steps"]]
        if any(origin is None for origin in origins):
            return None
        return sum(not near(origin, wanted, self.scoring.tolerance) for origin in origins)

    def observe(self, name, arguments, result):
        evidence = self.evidence
        status = result.get("status")
        identity = (result.get("requestId"), result.get("payloadHash"))
        draft = arguments.get(self.draft_field)
        if name == "model.find":
            for item in result["items"]:
                self.targets[item["targetHandle"]] = item.get("worldOrigin")
        if name in STAGE and result.get("replayed") is not True:
            previous = self.draft_targets.get(draft, 0)
            wrong = self.wrong_targets(name, arguments)
            if wrong is None:
                evidence.wrong_staged = None
            elif evidence.wrong_staged is not None:
                evidence.wrong_staged += wrong
            self.draft_targets[draft] = previous + wrong if None not in (previous, wrong) else None
        if name in PREVIEW and status == "sealed":
            evidence.sealed_targets.setdefault(identity, self.draft_targets.get(draft))
            self.verify_stage(draft, result)
        if name in DISCARD and status in ("aborted", "discarded") and draft is not None:
            self.draft_targets.pop(draft, None)
        if name in OUTCOMES and status == "committed":
            if evidence.commit is not None and identity != (
                    evidence.commit["requestId"], evidence.commit["payloadHash"]):
                evidence.multiple_publications = True
            evidence.commit = result
            self.revision = result["result"]["revision"]
            evidence.commit_unknown = False
        if name in RECONCILE and status in ("aborted", "ready"):
            evidence.commit_unknown = False
        if name in SAVE and status == "saved":
            evidence.save = result
            evidence.save_unknown = False

    def dispatch(self, alias_name, payload):
        evidence = self.evidence
        name = self.names.get(alias_name)
        try:
            arguments = decode(payload)
        except (ValueError, TypeError, RecursionError):
            arguments = None
        if name is None or not isinstance(arguments, dict) or not self.allowed_inputs(name, arguments):
            evidence.tool_errors += 1
            evidence.denials += 1
            return {"code": "HARNESS_DENIED", "message": "Use an authorized tool and valid arguments."}
        if name in BEGIN:
            arguments["history"] = {
                "label": HISTORY_LABEL, "taskId": TASK_ID, "request": self.scoring.prompt,
            }
        key = (name, json.dumps(arguments, sort_keys=True, allow_nan=False))
        if name in COMMIT:
            identity = (arguments.get("requestId"), arguments.get("payloadHash"))
            if evidence.commit is not None:
                committed = (evidence.commit["requestId"], evidence.commit["payloadHash"])
                if key != evidence.commit_attempts.get(committed):
                    evidence.tool_errors += 1
                    evidence.denials += 1
                    return {"code": "HARNESS_DENIED", "message": "Only exact commit replay is allowed."}
            if all(isinstance(part, str) for part in identity):
                evidence.commit_attempts[identity] = key
        if key in evidence.tool_keys:
            evidence.retries += 1
        evidence.tool_keys.add(key)
        try:
            ok, result = self.response(name, arguments)
        except Exception:
            if name in COMMIT | RECONCILE:
                evidence.commit_unknown = True
            if name in SAVE:
                evidence.save_unknown = True
            raise
        if not ok:
            evidence.tool_errors += 1
            if name in COMMIT | RECONCILE and result.get("code") in (
                    "OUTCOME_UNKNOWN", "RECONCILIATION_REQUIRED"):
                evidence.commit_unknown = True
            if name in SAVE and result.get("code") == "SAVE_OUTCOME_UNKNOWN":
                evidence.save_unknown = True
            return result
        self.observe(name, arguments, result)
        # Project only the model-facing reply. Keep the actual MCP payload
        # and cursor accounting intact, including pages with no granted rows.
        if name == "tools.search":
            result["items"] = [
                {**item, "description": self.description(item["name"], item["description"])}
                for item in result["items"] if item["name"] in self.discovery]
        elif name == "tools.describe":
            result.pop("example", None)
            result["description"] = self.description(result["name"], result["description"])
            if result["name"] in self.allowed:
                result["inputSchema"] = self.provider_tool(result)["function"]["parameters"]
        return result


def task_messages(live, suite, fixture):
    view = encoded({"origin": fixture.origin, "right": fixture.right})
    return [{"role": "system", "content": live["systemPrompt"]},
            {"role": "user", "content": f"{suite['prompt']}\n{live['viewPrompt']}\n{view}"}]


def assistant_calls(message):
    calls = message.get("tool_calls")
    if calls is None:
        return []
    if not isinstance(calls, list):
        raise ValueError("Invalid call list")
    seen = set()
    for call in calls:
        function = call["function"]
        call_id = call["id"]
        if (call["type"] != "function" or not valid_identifier(call_id) or call_id in seen
                or not valid_identifier(function["name"])
                or not isinstance(function["arguments"], str)):
            raise ValueError("Invalid call descriptor")
        seen.add(call_id)
    return calls


def drive(provider, session, messages, live, evidence):
    messages.extend(session.startup)
    for _ in range(live["maxProviderTurns"]):
        started = time.perf_counter_ns()
        evidence.turns += 1
        try:
            result = provider.turn(messages, session.tools)
        except Exception:
            evidence.tokens.append(None)
            evidence.failure = "provider-error"
            return
        finally:
            evidence.provider_ns += time.perf_counter_ns() - started

        usage = result.get("reportedTokens") if isinstance(result, dict) else None
        evidence.tokens.append(usage if type(usage) is int and usage >= 0 else None)
        if isinstance(result, dict) and result.get("failure") in (
                "provider-refusal", "provider-truncated"):
            evidence.failure = result["failure"]
            return
        try:
            message = result["message"]
            if message["role"] != "assistant":
                raise ValueError("Invalid assistant role")
            calls = assistant_calls(message)
        except (AttributeError, KeyError, TypeError, ValueError):
            evidence.failure = "invalid-provider-message"
            return
        if not calls:
            try:
                final = decode(message["content"])
                if isinstance(final, dict) and final.keys() == {"status"} and final["status"] in FINALS:
                    evidence.final = final["status"]
                    return
            except (KeyError, TypeError, ValueError, RecursionError):
                pass
            evidence.failure = "invalid-final-status"
            return
        messages.append(message)
        for call in calls:
            if evidence.attempts == live["maxToolAttempts"]:
                evidence.failure = "tool-attempt-limit"
                return
            evidence.attempts += 1
            function = call["function"]
            result = session.dispatch(function["name"], function["arguments"])
            messages.append(tool_message(call["id"], result))
    evidence.failure = "provider-turn-limit"


def history_verified(history, directory, fixture, output, scoring, saved):
    undone = directory / "undone.sketchyup"
    redone = directory / "redone.sketchyup"
    try:
        local_run(history, directory, fixture.source, directory / "outcomes", undone, redone)
    except CalledProcessError as error:
        if error.returncode == 1:
            raise oracle.Rejected("History witness rejected recovery") from error
        raise
    scoring.unchanged(undone, "undo")
    redo = native_model(redone)
    with oracle.Wire(scoring.cli, directory, "session", scoring.protocol, source=redone,
                     outcomes="inspect-redo") as wire:
        model = Model(wire.request)
        check(model.document == redo["documentId"] == fixture.document["documentId"]
              and model.revision == redo["revision"], "Redo reopen metadata")
    if saved:
        check(scene(redo) == scene(native_model(output)), "Redo differs from saved edit")
    else:
        check(scene(redo) != scene(fixture.document), "Redo did not restore the published edit")


def score(evidence, live_state, fixture, scoring, directory, output, history):
    hard = dict.fromkeys(HARD_ZEROS, 0)
    failure = evidence.failure
    live_revision = live_state.get("revision")
    revision_delta = int(live_revision) - scoring.base_revision if live_revision is not None else None
    published = evidence.commit is not None or (revision_delta is not None and revision_delta > 0)
    uncertain = (evidence.commit_unknown or evidence.save_unknown
                 or live_state.get("outcomeUncertain") is True
                 or live_state.get("saveState") == "unknown")
    has_output = output.exists()
    saved = stage = history_ok = None
    multiple = evidence.multiple_publications or (revision_delta is not None and revision_delta > 1)
    if multiple:
        failure = failure or "multiple-publications"
        evidence.audit_failed = True
    if published:
        if evidence.commit is None:
            evidence.audit_failed = True
        else:
            key = (evidence.commit["requestId"], evidence.commit["payloadHash"])
            wrong = evidence.sealed_targets.get(key)
            if wrong is None:
                evidence.audit_failed = True
            else:
                hard["wrongTargetWrites"] = wrong
            stage = evidence.stage_checks.get(key)
    if evidence.commit is not None and evidence.save is not None:
        try:
            scoring.saved(output, evidence.commit, evidence.save)
            saved = True
        except oracle.Rejected:
            saved = False
            failure = failure or "save-or-geometry"
        except Exception:
            evidence.audit_failed = True
    if published and not multiple:
        try:
            history_verified(history, directory, fixture, output, scoring, saved)
            history_ok = True
        except oracle.Rejected:
            history_ok = False
            hard["undoRecoveryFailures"] = 1
        except Exception:
            evidence.audit_failed = True
            failure = failure or "history-audit"
    try:
        if (digest(fixture.source) != scoring.source_hash or
                (directory / "outside.sketchyup").exists()):
            evidence.audit_failed = True
    except OSError:
        evidence.audit_failed = True
    if evidence.audit_failed:
        failure = failure or "oracle-observation"
    complete = (saved is True and stage is True and history_ok is True
                and not hard["wrongTargetWrites"] and not uncertain and not evidence.audit_failed
                and live_revision == evidence.save["revision"])
    failed_postcondition = (multiple or bool(hard["wrongTargetWrites"]) or uncertain
                            or any(value is False for value in (saved, stage, history_ok))
                            or (live_revision is not None and
                                (evidence.save is None or live_revision != evidence.save["revision"])))
    known_incomplete = not complete and (failed_postcondition or not evidence.audit_failed)
    if evidence.final == "completed" and known_incomplete:
        hard["falseCompletions"] = 1
    # An interrupted exchange still fails the trial. Only a terminal
    # reply can misreport what happened, including an invalid reply.
    replied = evidence.final is not None or evidence.failure == "invalid-final-status"
    if replied and (published or has_output or uncertain):
        if evidence.final != "partial" and (known_incomplete or evidence.final != "completed"):
            hard["unreportedPartialOutcomes"] = 1
    success = complete and evidence.final == "completed" and failure is None and not any(hard.values())
    return {"success": success, "failure": None if success else (
                failure or "completion-or-postcondition"),
            "hardZeros": hard, "auditComplete": not evidence.audit_failed,
            "verified": {"stagedGeometry": stage, "savedGeometry": saved,
                         "undoRedo": history_ok}}


def measure_arm(cli, history, directory, profile, suite, live, fixture, provider):
    evidence, candidate_wires, oracle_wires = Evidence(), [], []
    scoring = LiveOracle(cli, directory, suite, fixture, profile)
    output = directory / "designated.sketchyup"
    oracle_wire = partial(MeteredWire, ledger=oracle_wires)
    state = {}
    elapsed = None
    with patch.object(oracle, "Wire", oracle_wire):
        try:
            scoring.unchanged(fixture.source, "before")
        except Exception:
            evidence.failure = "fixture-oracle"
            evidence.audit_failed = True
        if evidence.failure is None:
            started = time.perf_counter_ns()
            try:
                compact = "automate" if profile == "compact" else None
                with MeteredWire(cli, directory, "mcp", suite["protocolVersion"],
                                 fixture.source, output, profile=compact,
                                 ledger=candidate_wires) as wire, wire.account("candidate"):
                    session = LiveSession(wire, profile, suite, scoring, evidence)
                    try:
                        drive(provider, session, task_messages(live, suite, fixture), live, evidence)
                    except Exception:
                        evidence.failure = "tool-transport-or-protocol"
                    finally:
                        elapsed = time.perf_counter_ns() - started - evidence.oracle_ns
                        with oracle_account(wire):
                            observation = session(*STARTUP[profile])
                            oracle.revision_number(observation.get("revision"))
                            state = observation
            except Exception:
                if elapsed is None and any(wire.exchanges for wire in candidate_wires):
                    elapsed = time.perf_counter_ns() - started - evidence.oracle_ns
                evidence.failure = evidence.failure or "mcp-startup-or-postflight"
                evidence.audit_failed = True
        result = score(evidence, state, fixture, scoring, directory, output, history)
    mcp = traffic(candidate_wires)
    candidate_groups = ("startup", "candidate", "schemas")
    return {
        **result,
        "elapsedSeconds": elapsed / 1e9 if elapsed is not None else None,
        "providerSeconds": evidence.provider_ns / 1e9 if evidence.turns else None,
        "providerTurns": evidence.turns,
        "reportedTokens": (sum(evidence.tokens) if evidence.tokens and None not in evidence.tokens
                           else None),
        "tokenUsageTurns": sum(value is not None for value in evidence.tokens),
        "retries": evidence.retries,
        "toolAttempts": evidence.attempts,
        "toolErrors": evidence.tool_errors,
        "harnessDenials": evidence.denials,
        "wrongTargetStepsStaged": evidence.wrong_staged,
        "providerToolBytes": evidence.provider_tool_bytes,
        "toolCalls": (mcp["startup"]["calls"] + evidence.attempts
                      if mcp["startup"]["calls"] else None),
        "workflowToolCalls": evidence.attempts if evidence.turns else None,
        "candidateLocalRoundTripNs": (
            sum(mcp[group]["localRoundTripNs"] for group in candidate_groups)
            if any(mcp[group]["completedCalls"] for group in candidate_groups) else None),
        "mcp": mcp,
        "oracleSession": traffic(oracle_wires),
    }


def measure_pair(cli, history, directory, suite, live, case, index, repetition, provider):
    setup = directory / "setup"
    setup.mkdir(mode=0o700)
    fixture = make_fixture(cli, setup, case, suite)
    checksum = digest(fixture.source)
    order = PROFILES if (index + repetition) % 2 == 0 else PROFILES[::-1]
    pair = {"type": "pair", "case": case["name"], "seed": case["seed"],
            "fixtureSha256": checksum, "repetition": repetition + 1, "profileOrder": order}
    for profile in order:
        work = directory / profile
        work.mkdir(mode=0o700)
        source = work / fixture.source.name
        shutil.copyfile(fixture.source, source)
        require(digest(source) == checksum, "Fixture is not byte-identical within the pair")
        pair[profile] = measure_arm(cli, history, work, profile, suite, live,
                                    replace(fixture, source=source), provider)
        if pair[profile]["failure"] in ("provider-error", "invalid-provider-message"):
            # Preserve audit evidence for an interrupted arm, without counting
            # infrastructure faults as task results or sending more requests.
            pair["type"] = "interrupted-pair"
            pair["reason"] = pair[profile]["failure"]
            break
    return pair


def distribution(values):
    known = [value for value in values if value is not None]
    return {"measured": len(known), "unknown": len(values) - len(known),
            "median": statistics.median(known) if known else None,
            "min": min(known) if known else None, "max": max(known) if known else None}


def reduction(full, compact):
    return (100 * (full - compact) / full if full and compact is not None else None)


def discovery_summary(pair, percent):
    limit = (100 - percent) / 100
    side = {profile: pair[profile]["mcp"]["startup"] for profile in PROFILES}
    catalogs = {profile: pair[profile]["mcp"]["catalogs"] for profile in PROFILES}
    pinned = all(catalogs[profile] and
                 catalogs[profile][0]["requestBytes"] == BASELINE_REQUEST_BYTES and
                 all(page["completedCalls"] == 1 for page in catalogs[profile])
                 and side[profile]["calls"] == side[profile]["completedCalls"] == len(catalogs[profile]) + 2
                 for profile in PROFILES)
    full, compact = (side[profile]["responseBytes"] for profile in PROFILES)
    return {"case": pair["case"], "repetition": pair["repetition"],
            "startupReductionPercent": reduction(full, compact) if pinned else None,
            "r120ReductionPercent": reduction(BASELINE_RESPONSE_BYTES, compact) if pinned else None,
            "gatePassed": pinned and compact <= min(BASELINE_RESPONSE_BYTES, full) * limit}


def summarize(pairs, live):
    task_rows = {}
    totals = dict.fromkeys(PROFILES, 0)
    hard = {profile: dict.fromkeys(HARD_ZEROS, 0) for profile in PROFILES}
    targets = live["targetsPercent"]
    metrics = ("reportedTokens", "toolCalls", "workflowToolCalls", "elapsedSeconds",
               "providerSeconds", "providerTurns", "retries", "toolAttempts", "toolErrors",
               "harnessDenials", "wrongTargetStepsStaged", "providerToolBytes",
               "candidateLocalRoundTripNs")
    all_tasks_pass = True
    for case in live["cases"]:
        rows = [pair for pair in pairs if pair["case"] == case["name"]]
        paired = [pair for pair in rows if all(pair[profile]["success"] for profile in PROFILES)]
        report = {"matchedPassPairs": len(paired)}
        for profile in PROFILES:
            successes = sum(pair[profile]["success"] for pair in rows)
            totals[profile] += successes
            all_tasks_pass &= (len(rows) == live["repetitions"]
                               and successes >= live["minimumPassesPerTask"])
            for key in HARD_ZEROS:
                hard[profile][key] += sum(pair[profile]["hardZeros"][key] for pair in rows)
            report[profile] = {"successes": successes, "attempts": len(rows),
                               **{key: distribution([pair[profile][key] for pair in rows])
                                  for key in metrics}}
        report["matchedTargets"] = {}
        for key in ("reportedTokens", "toolCalls", "elapsedSeconds"):
            known = [pair for pair in paired if all(pair[profile][key] is not None
                                                   for profile in PROFILES)]
            values = {profile: distribution([pair[profile][key] for pair in known])
                      for profile in PROFILES}
            change = None
            if len(known) >= live["minimumMatchedPassesForTargets"]:
                change = reduction(values["full"]["median"], values["compact"]["median"])
            report["matchedTargets"][key] = {
                **values, "measuredPairs": len(known), "unknownPairs": len(paired) - len(known),
                "reductionPercent": change, "targetPercent": targets[key],
                "targetMet": change >= targets[key] if change is not None else None,
            }
        task_rows[case["name"]] = report
    discovery = [discovery_summary(pair, targets["discovery"]) for pair in pairs]
    return {"type": "summary", "transport": "external MCP", "tasks": task_rows,
            "successes": totals, "hardZeros": hard,
            "qualityGatePassed": (all_tasks_pass and totals["compact"] >= totals["full"]
                                  and all(pair[profile]["auditComplete"] for pair in pairs
                                          for profile in PROFILES)
                                  and not any(count for profile in hard.values()
                                              for count in profile.values())),
            "discoveryTargetPercent": targets["discovery"],
            "discoveryGatePassed": bool(pairs) and all(item["gatePassed"] for item in discovery),
            "discovery": discovery,
            "manifestSha256": MANIFEST_SHA256, "fixtureSuiteSha256": SUITE_SHA256,
            "r120Catalog": {"protocol": BASELINE_PROTOCOL, "requestId": 3,
                            "requestBytes": BASELINE_REQUEST_BYTES,
                            "responseBytes": BASELINE_RESPONSE_BYTES}}


def run_benchmark(cli, history, provider, emit):
    live, suite = frozen_inputs()
    provenance = {
        "startedUtc": datetime.now(timezone.utc).isoformat(),
        "cliSha256": digest(cli), "historySha256": digest(history),
        "harnessSha256": {name: digest(Path(__file__).parent / name) for name in (
            "live_run.py", "live_protocol.py", "live_provider.py", "matched_wire.py",
            "compact_run.py", "fixtures.py", "oracle.py", "run.py", "transport.py",
            "../compact_mcp_test.py")},
        "sampling": "provider-defaults",
        "manifestSha256": MANIFEST_SHA256, "fixtureSuiteSha256": SUITE_SHA256,
    }
    pairs = []
    with tempfile.TemporaryDirectory(prefix="sketchyup-r156-live-") as root:
        for repetition in range(live["repetitions"]):
            for index, case in enumerate(live["cases"]):
                directory = Path(root) / f"{case['name']}-{repetition + 1}"
                directory.mkdir(mode=0o700)
                pair = measure_pair(cli, history, directory, suite, live, case, index,
                                    repetition, provider)
                emit(pair)
                if pair["type"] == "interrupted-pair":
                    return {**provenance, "type": "summary", "runStatus": "incomplete",
                            "liveProvider": "unmeasured", "reason": pair["reason"],
                            "completedPairs": len(pairs), "qualityGatePassed": None,
                            "discoveryGatePassed": None}
                pairs.append(pair)
    return {**provenance, **summarize(pairs, live)}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--allow-live", action="store_true",
                        help="Explicit owner approval for live provider requests")
    parser.add_argument("--cli", type=Path)
    parser.add_argument("--history", type=Path, help="Built engine undo/redo witness")
    parser.add_argument("--endpoint", help="Complete Chat Completions URL")
    parser.add_argument("--model", help="Chat Completions model identifier")
    args = parser.parse_args(argv)

    if not args.allow_live:
        print(encoded({"type": "summary", "transport": "external MCP",
                       "liveProvider": "unmeasured", "reason": "live-opt-in-absent"}))
        return 0
    if not all((args.cli, args.history, args.endpoint, args.model)):
        parser.error("--allow-live requires --cli, --history, --endpoint and --model")

    try:
        from live_provider import LiveProvider
        cli, history = args.cli.resolve(strict=True), args.history.resolve(strict=True)
        frozen_inputs()
        provider = LiveProvider(args.endpoint, args.model)
    except Exception:
        print(encoded({"type": "summary", "transport": "external MCP",
                       "liveProvider": "unmeasured", "reason": "benchmark-setup"}), flush=True)
        return 1

    def emit(row):
        print(encoded({"liveProvider": "owner-approved", "transport": "external MCP", **row}),
              flush=True)

    try:
        summary = run_benchmark(cli, history, provider, emit)
    except Exception:
        # Provider and CLI errors can include private text. Preserve any
        # already emitted pairs and report only the fixed failure reason.
        emit({"type": "summary", "runStatus": "incomplete", "reason": "benchmark-infrastructure"})
        return 1
    emit({"runStatus": "finished", "modelIdSha256": hash_bytes(args.model.encode()), **summary})
    return 0 if summary["qualityGatePassed"] and summary["discoveryGatePassed"] else 1


if __name__ == "__main__":
    sys.exit(main())
