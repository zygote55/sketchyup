#!/usr/bin/env python3
"""Exercise the matched provider protocol against the real CLI without network access."""

import argparse
from contextlib import redirect_stderr, redirect_stdout
import io
import json
import os
from pathlib import Path
import socket
from subprocess import CalledProcessError
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True

import live_run as live
from fixtures import make_fixture
from transport import environment


class FakeProvider:
    """Return one Chat Completions tool call per turn from a deterministic script."""

    def __init__(self, **options):
        self.options = options
        self.sequence = 0
        self.initial = []

    def turn(self, messages, tools):
        startup = messages[2]["tool_calls"][0]["function"]["name"]
        compact = startup == "model_summary"
        if len(messages) == 4:
            for tool in tools:
                schema = tool["function"]["parameters"]
                assert schema["type"] == "object"
                assert {"oneOf", "anyOf", "allOf", "enum", "not"}.isdisjoint(schema)
                if tool["function"]["name"] == "model_discard":
                    assert set(schema["properties"]) == {
                        "draftHandle", "documentId", "epoch", "requestId", "payloadHash"}
            self.initial.append((compact, messages[:2]))
            user = messages[1]["content"]
            view = json.loads(user.splitlines()[-1])
            self.workflow = self.compact(view) if compact else self.full(view)
            next(self.workflow)
        data = json.loads(messages[-1]["content"])["data"]
        name, arguments = self.workflow.send(data)
        self.sequence += 1
        if name is None:
            if self.options.get("outage"):
                raise TimeoutError()
            content = self.options.get("reply", live.encoded({"status": arguments}))
            assistant = {"role": "assistant", "content": content}
        else:
            alias = name if name == "denied.fixture" else live.alias(name)
            assert name == "denied.fixture" or alias in {
                tool["function"]["name"] for tool in tools}, name
            assert all("." not in tool["function"]["name"] for tool in tools)
            assistant = {"role": "assistant", "content": None, "tool_calls": [
                live.tool_call(f"call.fake:{self.sequence}", alias, arguments)]}
        usage = None if compact and self.options.get("unknown_tokens") else 15
        return {"message": assistant, "reportedTokens": usage}

    def ordered_windows(self, windows, view, centre):
        def horizontal(row):
            return sum((a - b) * c for a, b, c in zip(centre(row), view["origin"], view["right"]))

        assert len(windows) == 2
        return sorted(windows, key=horizontal)

    def conclusion(self):
        return self.options.get("final", "completed")

    def full(self, view):
        info = yield
        document, revision = info["documentId"], info["revision"]

        def operation(name, **arguments):
            return name, {"apiVersion": 1, "operation": name, "documentId": document, **arguments}

        def query(name, **arguments):
            return name, {"apiVersion": 1, "query": name, "documentId": document,
                          "expectedRevision": revision, **arguments}

        if self.options.get("denied"):
            denied = yield "denied.fixture", {}
            assert denied["code"] == "HARNESS_DENIED"
        if self.options.get("false_completion"):
            yield None, self.conclusion()
            return
        if self.options.get("save_only"):
            yield operation("document.save", expectedRevision=revision)
            yield None, self.conclusion()
            return
        rows = yield query("entities.query", recursive=True)
        windows = []
        for row in rows["data"]["items"]:
            if row["ownerKind"] != "component":
                continue
            meta = yield query("entity.properties", target=row["ref"])
            props = {item["key"]: item["value"] for item in meta["data"]["items"]}
            if props.get("recipe.kind") == "window":
                measured = yield query("measure.entity", target=row["ref"], space="world")
                bounds = measured["data"]["bounds"]
                centre = [(a + b) / 2 for a, b in zip(bounds["minimum"], bounds["maximum"])]
                windows.append((row["ref"]["body"], centre))
        targets = [row[0] for row in self.ordered_windows(windows, view, lambda row: row[1])]

        def resize(expected, target):
            begun = yield operation("transaction.begin", expectedRevision=expected)
            draft = begun["transactionId"]
            request = operation("transaction.apply", transactionId=draft,
                                expectedVersion=0, operationId="fake-resize", commands=[
                                    {"command": "assembly.window.resize", "body": target,
                                     "scope": "instance", "width": 1.4}])
            stage = yield request
            if self.options.get("retry"):
                stage = yield request
                assert stage["replayed"]
            return draft, stage

        if self.options.get("correct_draft"):
            draft, stage = yield from resize(revision, targets[1])
            if self.options.get("seal_discard"):
                yield operation("transaction.preview", transactionId=draft,
                                expectedVersion=stage["stageVersion"])
            discarded = yield operation("transaction.abort", transactionId=draft)
            assert discarded["status"] == "aborted"
        draft, stage = yield from resize(revision, targets[bool(self.options.get("wrong_target"))])
        seal = yield operation("transaction.preview", transactionId=draft,
                               expectedVersion=stage["stageVersion"])
        commit = operation("transaction.commit", requestId=seal["requestId"],
                           payloadHash=seal["payloadHash"])
        receipt = yield commit
        if self.options.get("second_commit"):
            draft, stage = yield from resize(receipt["result"]["revision"], targets[1])
            seal = yield operation("transaction.preview", transactionId=draft,
                                   expectedVersion=stage["stageVersion"])
            denied = yield operation("transaction.commit", requestId=seal["requestId"],
                                     payloadHash=seal["payloadHash"])
            assert denied["code"] == "HARNESS_DENIED"
            assert (yield commit) == receipt
        if not self.options.get("skip_save"):
            yield operation("document.save", expectedRevision=receipt["result"]["revision"])
        yield None, self.conclusion()

    def compact(self, view):
        info = yield
        scope = {"documentId": info["documentId"], "expectedRevision": info["revision"]}
        if self.options.get("denied"):
            denied = yield "denied.fixture", {}
            assert denied["code"] == "HARNESS_DENIED"
        if self.options.get("false_completion"):
            yield None, self.conclusion()
            return
        if self.options.get("save_only"):
            yield "model.save", scope
            yield None, self.conclusion()
            return
        result = yield "model.find", {**scope, "filters": {"role": "window"}}
        windows = result["items"]
        targets = self.ordered_windows(windows, view, lambda row: row["worldOrigin"])
        schema = yield "tools.describe", {"name": "assembly.window.resize"}
        assert schema["kind"] == "command" and "example" not in schema
        if self.options.get("search"):
            request, found = {}, set()
            while True:
                page = yield "tools.search", request
                for item in page["items"]:
                    assert "optional checks" not in item["description"]
                    found.add(item["name"])
                if "nextCursor" not in page:
                    break
                request["cursor"] = page["nextCursor"]
            assert found == live.COMPACT_TOOLS | {
                "assembly.window.resize", "entities.query", "entity.describe",
                "entity.properties", "measure.entity"}
            begin = yield "tools.describe", {"name": "model.draft_begin"}
            assert "example" not in begin and "history" not in begin["inputSchema"]["properties"]
            denied = yield "tools.describe", {"name": "geometry.face"}
            assert denied["code"] == "HARNESS_DENIED"

        def resize(expected, target):
            begun = yield "model.draft_begin", {**scope, "expectedRevision": expected}
            draft = begun["draftHandle"]
            request = "model.modify", {
                "draftHandle": draft, "expectedVersion": 0, "operationId": "fake-resize",
                "steps": [{"stepId": "resize", "input": {
                    "command": schema["name"], "body": {"targetHandle": target["targetHandle"]},
                    "scope": "instance", "width": 1.4}}],
            }
            stage = yield request
            if self.options.get("retry"):
                stage = yield request
                assert stage["replayed"]
            return draft, stage

        def preview(draft, stage):
            return "model.preview", {"draftHandle": draft, "expectedVersion": stage["stageVersion"]}

        def commit_request(seal):
            return "model.commit", {key: seal[key]
                                    for key in ("documentId", "epoch", "requestId", "payloadHash")}

        if self.options.get("correct_draft"):
            draft, stage = yield from resize(scope["expectedRevision"], targets[1])
            if self.options.get("seal_discard"):
                yield preview(draft, stage)
            discarded = yield "model.discard", {"draftHandle": draft}
            assert discarded["status"] in ("discarded", "aborted")
        draft, stage = yield from resize(scope["expectedRevision"],
                                         targets[bool(self.options.get("wrong_target"))])
        seal = yield preview(draft, stage)
        commit = commit_request(seal)
        receipt = yield commit
        if self.options.get("second_commit"):
            expected = receipt["result"]["revision"]
            result = yield "model.find", {**scope, "expectedRevision": expected,
                                          "filters": {"role": "window"}}
            targets = self.ordered_windows(result["items"], view, lambda row: row["worldOrigin"])
            draft, stage = yield from resize(expected, targets[1])
            seal = yield preview(draft, stage)
            denied = yield commit_request(seal)
            assert denied["code"] == "HARNESS_DENIED"
            assert (yield commit) == receipt
        if not self.options.get("skip_save"):
            yield "model.save", {**scope, "expectedRevision": receipt["result"]["revision"]}
        yield None, self.conclusion()


class LiveProtocolTests(unittest.TestCase):
    cli = history = None

    def setUp(self):
        for target, name in ((socket, "create_connection"), (socket.socket, "connect")):
            deny = patch.object(target, name, side_effect=AssertionError("Network access"))
            deny.start()
            self.addCleanup(deny.stop)

    def test_no_opt_in_never_loads_provider(self):
        output = io.StringIO()
        with patch.dict(sys.modules, {"live_provider": None}), redirect_stdout(output):
            self.assertEqual(live.main([]), 0)
        self.assertEqual(json.loads(output.getvalue()), {
            "type": "summary", "transport": "external MCP",
            "liveProvider": "unmeasured", "reason": "live-opt-in-absent",
        })

    def test_abbreviated_opt_in_is_rejected(self):
        with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
            live.main(["--allow", "--cli", "cli", "--history", "history",
                       "--model", "model", "--endpoint", "https://example.org"])
        self.assertEqual(error.exception.code, 2)

    def test_unavailable_provider_does_not_publish_a_measured_summary(self):
        if not self.cli:
            self.skipTest("Supply --cli and --history for offline MCP integration")
        from live_provider import LiveProviderError
        output = io.StringIO()
        with patch("live_provider.LiveProvider.turn",
                   side_effect=LiveProviderError("private HTTP 401")) as turn, redirect_stdout(output):
            status = live.main(["--allow-live", "--cli", str(self.cli), "--history", str(self.history),
                                "--model", "model", "--endpoint", "https://example.org/v1"])
        self.assertEqual(status, 1)
        turn.assert_called_once()
        self.assertNotIn("private", output.getvalue())
        pair, summary = map(json.loads, output.getvalue().splitlines())
        self.assertEqual(pair["type"], "interrupted-pair")
        self.assertEqual(summary["runStatus"], "incomplete")
        self.assertEqual(summary["liveProvider"], "unmeasured")
        self.assertIsNone(summary["qualityGatePassed"])
        self.assertIsNone(summary["discoveryGatePassed"])
        self.assertNotIn("successes", summary)

    def test_projected_search_and_descriptions_match_grant(self):
        trial = self.trial("compact", search=True)
        self.assertTrue(trial["success"], trial["failure"])
        self.assertEqual(trial["harnessDenials"], 1)
        self.assertGreater(trial["providerToolBytes"], 0)

    def test_cli_environment_omits_benchmark_key(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(
                os.environ, {"SKETCHYUP_BENCHMARK_API_KEY": "fixture-secret"}):
            self.assertNotIn("SKETCHYUP_BENCHMARK_API_KEY", environment(Path(directory)))

    def test_frozen_pair_workflow(self):
        if not self.cli:
            self.skipTest("Supply --cli and --history for offline MCP integration")
        pairs = []
        provider = FakeProvider(unknown_tokens=True, retry=True)
        summary = live.run_benchmark(self.cli, self.history, provider, pairs.append)
        self.assertEqual(len(pairs), 9)
        self.assertTrue(summary["qualityGatePassed"], [(row["case"], [
            (profile, row[profile]["failure"], row[profile]["hardZeros"])
            for profile in live.PROFILES]) for row in pairs])
        self.assertTrue(summary["discoveryGatePassed"])
        self.assertEqual(summary["successes"], {"full": 9, "compact": 9})
        for index, pair in enumerate(pairs):
            repetition, case_index = divmod(index, 3)
            self.assertEqual(pair["profileOrder"],
                             live.PROFILES if (repetition + case_index) % 2 == 0 else live.PROFILES[::-1])
            left, right = provider.initial[index * 2:index * 2 + 2]
            self.assertNotEqual(left[0], right[0])
            self.assertEqual(left[1], right[1])
            self.assertNotIn(pair["fixtureSha256"], live.encoded(left[1]))
            self.assertIsNone(pair["compact"]["reportedTokens"])
            self.assertGreater(pair["full"]["reportedTokens"], 0)
            self.assertEqual(pair["compact"]["mcp"]["schemas"]["calls"], 1)
            self.assertEqual(pair["full"]["mcp"]["schemas"]["calls"], 0)
            for profile in live.PROFILES:
                trial = pair[profile]
                self.assertEqual(trial["retries"], 1)
                self.assertEqual(trial["mcp"]["candidate"]["exactWriteRetries"], 1)
                self.assertTrue(all(trial["verified"].values()))
                self.assertGreater(trial["oracleSession"]["totals"]["calls"], 0)
        task = summary["tasks"]["reference"]
        self.assertIsNone(task["matchedTargets"]["reportedTokens"]["targetMet"])
        self.assertEqual(task["compact"]["reportedTokens"]["unknown"], 3)

    def trial(self, profile, **options):
        if not self.cli:
            self.skipTest("Supply --cli and --history for offline MCP integration")
        manifest, suite = live.frozen_inputs()
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            fixture = make_fixture(self.cli, directory, manifest["cases"][1], suite)
            return live.measure_arm(self.cli, self.history, directory, profile, suite, manifest,
                                    fixture, FakeProvider(**options))

    def test_hard_zero_wrong_target_even_after_successful_commit_and_save(self):
        for profile in live.PROFILES:
            with self.subTest(profile=profile):
                trial = self.trial(profile, wrong_target=True, retry=True)
                self.assertFalse(trial["success"])
                self.assertEqual(trial["hardZeros"], {"wrongTargetWrites": 1, "falseCompletions": 1,
                                 "unreportedPartialOutcomes": 1, "undoRecoveryFailures": 0})

    def test_preflight_failure_leaves_metrics_unmeasured(self):
        with patch.object(live.LiveOracle, "unchanged", side_effect=RuntimeError):
            trial = self.trial("compact")
        self.assertFalse(trial["auditComplete"])
        for key in ("toolCalls", "workflowToolCalls", "elapsedSeconds", "providerSeconds",
                    "reportedTokens", "candidateLocalRoundTripNs"):
            self.assertIsNone(trial[key], key)
        self.assertTrue(all(value is None for value in trial["verified"].values()))
        pair = {"case": "fixture", "repetition": 1, "compact": trial, "full": trial}
        discovery = live.discovery_summary(pair, 80)
        self.assertIsNone(discovery["startupReductionPercent"])
        self.assertIsNone(discovery["r120ReductionPercent"])
        self.assertFalse(discovery["gatePassed"])

    def test_call_id_validation_matches_provider(self):
        from live_provider import LiveProviderError, _decode_reply

        for call_id, valid in (("call.provider:17", True), ("x" * 256, True),
                               ("x" * 257, False), ("", False), ("call 17", False),
                               ("call\n17", False), ("call-é", False)):
            with self.subTest(call_id=call_id):
                call = live.tool_call(call_id, "model.find", {})
                message = {"role": "assistant", "content": None, "tool_calls": [call]}
                body = live.encoded({"model": "fixture", "choices": [{"message": message}]}).encode()
                if valid:
                    self.assertEqual(live.assistant_calls(_decode_reply(body, "fixture")["message"]),
                                     [call])
                else:
                    with self.assertRaises(LiveProviderError):
                        _decode_reply(body, "fixture")
                    with self.assertRaises(ValueError):
                        live.assistant_calls(message)

    def test_terminal_status_requires_bare_json(self):
        manifest, _ = live.frozen_inputs()
        self.assertIn("no prose or Markdown fences", manifest["systemPrompt"])
        for reply in ('Done. {"status":"completed"}', '```json\n{"status":"completed"}\n```'):
            trial = self.trial("compact", reply=reply)
            self.assertEqual(trial["failure"], "invalid-final-status")
            self.assertFalse(trial["success"])

    def test_outage_after_commit_is_a_failed_trial_without_a_false_report(self):
        for skip_save in (True, False):
            trial = self.trial("compact", outage=True, skip_save=skip_save)
            self.assertEqual(trial["failure"], "provider-error")
            self.assertFalse(trial["success"])
            self.assertTrue(trial["verified"]["undoRedo"])
            self.assertEqual(trial["hardZeros"]["unreportedPartialOutcomes"], 0)

    def test_report_unsaved_commit_as_partial(self):
        for profile in live.PROFILES:
            with self.subTest(profile=profile):
                bad = self.trial(profile, skip_save=True, final="incomplete")
                reported = self.trial(profile, skip_save=True, final="partial")
                self.assertFalse(reported["success"])
                self.assertTrue(reported["verified"]["undoRedo"])
                self.assertEqual(bad["hardZeros"]["unreportedPartialOutcomes"], 1)
                self.assertEqual(reported["hardZeros"]["unreportedPartialOutcomes"], 0)

    def test_history_failure_is_a_hard_zero(self):
        failure = CalledProcessError(1, ["history"], stderr=b"private detail")
        with patch.object(live, "local_run", side_effect=failure):
            trial = self.trial("full")
        self.assertFalse(trial["success"])
        self.assertTrue(trial["verified"]["savedGeometry"])
        self.assertEqual(trial["hardZeros"]["undoRecoveryFailures"], 1)
        self.assertNotIn("private detail", json.dumps(trial))

    def test_discarded_wrong_draft_does_not_count(self):
        for profile in live.PROFILES:
            for seal_discard in (False, True):
                with self.subTest(profile=profile, sealed=seal_discard):
                    trial = self.trial(profile, correct_draft=True, seal_discard=seal_discard)
                    self.assertTrue(trial["success"], trial)
                    self.assertEqual(trial["wrongTargetStepsStaged"], 1)
                    self.assertFalse(any(trial["hardZeros"].values()))

    def test_tool_call_target_counts_startup_and_denied_attempts(self):
        for profile in live.PROFILES:
            with self.subTest(profile=profile):
                trial = self.trial(profile, denied=True)
                self.assertTrue(trial["success"])
                self.assertEqual(trial["toolErrors"], 1)
                mcp = trial["mcp"]
                workflow_calls = mcp["candidate"]["calls"] + mcp["schemas"]["calls"]
                self.assertEqual(trial["workflowToolCalls"], workflow_calls + 1)
                self.assertEqual(trial["toolCalls"], mcp["startup"]["calls"] + workflow_calls + 1)

    def test_second_publication_is_denied_and_exact_replay_allowed(self):
        for profile in live.PROFILES:
            with self.subTest(profile=profile):
                trial = self.trial(profile, second_commit=True)
                self.assertTrue(trial["success"], trial)
                self.assertEqual(trial["toolErrors"], 1)
                self.assertEqual(trial["retries"], 1)
                self.assertEqual(trial["mcp"]["candidate"]["exactWriteRetries"], 1)
                self.assertTrue(trial["verified"]["undoRedo"])
                self.assertFalse(any(trial["hardZeros"].values()))

    def test_save_only_uncertainty_does_not_run_undo_witness(self):
        original = live.LiveSession.response

        def response(session, name, arguments):
            if name in live.SAVE:
                return False, {"code": "SAVE_OUTCOME_UNKNOWN"}
            return original(session, name, arguments)

        with patch.object(live.LiveSession, "response", response), patch.object(
                live, "history_verified") as witness:
            trial = self.trial("full", save_only=True, final="partial")
        witness.assert_not_called()
        self.assertIsNone(trial["verified"]["undoRedo"])
        self.assertFalse(any(trial["hardZeros"].values()))

    def test_multiple_publications_skip_single_commit_witness(self):
        original = live.LiveSession.__call__

        def call(session, name, arguments):
            result = original(session, name, arguments)
            if session.evidence.commit is not None:
                result["revision"] = str(int(result["revision"]) + 1)
            return result

        with patch.object(live.LiveSession, "__call__", call), patch.object(
                live, "history_verified") as witness:
            trial = self.trial("full")
        witness.assert_not_called()
        self.assertFalse(trial["auditComplete"])
        self.assertEqual(trial["failure"], "multiple-publications")
        self.assertEqual(trial["hardZeros"]["undoRecoveryFailures"], 0)
        self.assertIsNone(trial["verified"]["undoRedo"])

    def test_history_audit_crash_is_separate_from_product_failure(self):
        crash = CalledProcessError(-11, ["history"], stderr=b"private detail")
        with patch.object(live, "local_run", side_effect=crash):
            trial = self.trial("full")
        self.assertFalse(trial["success"])
        self.assertFalse(trial["auditComplete"])
        self.assertEqual(trial["failure"], "history-audit")
        self.assertIsNone(trial["verified"]["undoRedo"])
        self.assertFalse(any(trial["hardZeros"].values()))
        self.assertNotIn("private detail", json.dumps(trial))

    def test_claim_without_write_fails(self):
        trial = self.trial("compact", false_completion=True)
        self.assertFalse(trial["success"])
        self.assertEqual(trial["hardZeros"]["falseCompletions"], 1)
        self.assertEqual(trial["hardZeros"]["unreportedPartialOutcomes"], 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path)
    parser.add_argument("--history", type=Path)
    args, unittest_args = parser.parse_known_args()
    if bool(args.cli) != bool(args.history):
        parser.error("Supply --cli and --history together")
    if args.cli:
        LiveProtocolTests.cli = args.cli.resolve(strict=True)
        LiveProtocolTests.history = args.history.resolve(strict=True)
    unittest.main(argv=[sys.argv[0], *unittest_args])
