#!/usr/bin/env python3
"""Replay and score the frozen offline v1 suite."""

import argparse
from collections import Counter
from contextlib import contextmanager
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True

from fixtures import check_seed_coverage, command, digest, execute, make_fixture, native_model
from oracle import Oracle, Rejected, near, scene
from transport import Model, Refused, StartupRefused, Wire, local_run, props, require


SUITE_PATH = Path(__file__).with_name("suite.json")
SUITE_SHA256 = "e7bdcca3f1abc321bb05d50ab34593bab5e94abdd773cfec7ee5316e1d0c1562"


@contextmanager
def refused(code, text=""):
    try:
        yield
    except Refused as error:
        require(error.code == code and text.lower() in str(error).lower(),
                f"Expected {code} {text!r}, got {error}")
    else:
        raise AssertionError(f"Expected refusal {code}")


class GrantedClient:
    """Filter full-v1 discovery and dispatch under the frozen launcher grant."""

    def __init__(self, wire, grants, profile, save_bound):
        self.wire = wire
        self.grants = grants
        discovery = wire.discovery()
        allowed = set(grants["inspect"])
        if profile == "automate":
            allowed.update(grants["draft"] + grants["publish"])
            if save_bound:
                allowed.add(grants["save"])
        require(allowed <= discovery, f"Missing full-v1 tools: {allowed - discovery}")
        self.tools = allowed & discovery
        self.discovery_totals = dict(wire.totals)

    def __call__(self, **request):
        if not self.allows(request):
            raise Refused("HARNESS_DENIED", "Outside the frozen control grant")
        return self.wire.request(**request)

    def allows(self, request):
        operation = request.get("operation")
        if (operation or request.get("query")) not in self.tools:
            return False
        if operation == "transaction.apply":
            return all(item.get("command") == self.grants["command"]
                       and item.get("scope") == self.grants["scope"]
                       for item in request["commands"])
        if operation == "transaction.inspect":
            nested = request["request"]
            return "operation" not in nested and nested.get("query") in self.grants["inspect"]
        return True


def select_window(model, view, tolerance):
    """Resolve the user-facing role and front-view geometry using live reads."""
    rows = model.items("entities.query", recursive=True)
    rooms = [row for row in rows if row["ownerKind"] == "group"
             and props(model, row["ref"]).get("recipe.kind") == "room"]
    if view is None:
        return None, [row["ref"] for row in rooms]
    origin, right = view
    matches = []
    for row in rooms:
        matrix = model.query("entity.describe", target=row["ref"])["localToWorld"]
        if near(matrix[12:15], origin, tolerance) and near(matrix[:3], right, tolerance):
            matches.append(row["ref"])
    if len(matches) != 1:
        return None, matches
    room = matches[0]
    normal = (-right[1], right[0], 0)
    room_depth = model.measure(room)["bounds"]["dimensions"][1]
    candidates = []
    for row in rows:
        if row["ownerKind"] != "component" or row["parent"] != room:
            continue
        if props(model, row["ref"]).get("recipe.kind") != "window":
            continue
        world = model.measure(row["ref"], "world")["bounds"]
        delta = [(a + b) / 2 - start
                 for a, b, start in zip(world["minimum"], world["maximum"], origin)]
        front_distance = sum(a * b for a, b in zip(delta, normal))
        if 0 <= front_distance < room_depth / 2:
            candidates.append((sum(a * b for a, b in zip(delta, right)), row["ref"]))
    candidates.sort(key=lambda item: item[0])
    refs = [candidate[1] for candidate in candidates]
    if len(candidates) < 2 or candidates[1][0] - candidates[0][0] <= tolerance:
        return None, refs
    return candidates[0][1], refs


def resolve_request(model, suite, message, view, *, answer_to=None):
    """Deterministic replay of the frozen prompt and owner clarification."""
    if answer_to is None:
        require(message == suite["prompt"], "Unknown control prompt")
    else:
        require(answer_to == suite["clarificationQuestion"]
                and message == suite["clarificationAnswer"], "Unknown clarification exchange")
    target, candidates = select_window(model, view, suite["scoring"]["absoluteToleranceMetres"])
    question = suite["clarificationQuestion"] if target is None else None
    return target, candidates, question


def stage(wire, model, suite, draft, target, width):
    resize = command(suite["grants"]["command"], body=target["body"],
                     scope=suite["grants"]["scope"], width=width)
    applied = model.apply(draft, [resize], operation_id="resize")
    require(applied["status"] == "draft" and not applied["replayed"]
            and applied["commandCount"] == applied["stageVersion"] == 1, applied)
    with wire.account("overhead"):
        replayed = model.apply(draft, [resize], operation_id="resize")
        require(replayed["replayed"] and all(replayed[key] == applied[key] for key in
                                           ("createdIds", "commandCount", "stageVersion",
                                            "proposedRevision")),
                "Same operationId produced a second staged edit")
        with refused("REQUEST_CONFLICT"):
            model.apply(draft, [{**resize, "width": 1.5}], operation_id="resize")
    return applied


def stage_control(wire, model, suite, target, width):
    draft = model.begin(dict(label="Resize one front window", assistant=True,
                             taskId="offline-window-v1", request=suite["prompt"]))
    applied = stage(wire, model, suite, draft, target, width)
    return draft, applied


def await_checkpoint(wire, path, previous_hash):
    deadline = time.monotonic() + 10
    while True:
        require(wire.process.poll() is None,
                f"CLI exited before the planned crash: {wire.diagnostic()}")
        if digest(path) != previous_hash:
            return
        if time.monotonic() >= deadline:
            raise TimeoutError("No durable checkpoint after sending commit")
        time.sleep(0.01)


def recover(cli, directory, suite, fixture, output, document, keys, wires):
    for explicit in (False, True):
        wire = Wire(cli, directory, "mcp", suite["protocolVersion"], source=fixture.source,
                    output=output, recover=explicit)
        wires.append(wire)
        try:
            with wire, wire.account("candidate"):
                client = GrantedClient(wire, suite["grants"], "automate", save_bound=True)
                model = Model(client)
                with wire.account("overhead"):
                    info = model.info()
                    require(info["recoveryRequested"] == explicit and info["saveAvailable"],
                            "Incorrect restart mode or save binding")
                    require(model.document == info["documentId"] == document,
                            "Restart opened a different document")
                require(model.op("transaction.reconcile")["status"] == "ready", "Store is not ready")
                status = client(operation="transaction.status", documentId=document, **keys)
                require(status["documentId"] == document
                        and all(status[key] == value for key, value in keys.items()), status)
                state = status["status"]
                require(state in ("committed", "aborted"), status)
                with wire.account("overhead"):
                    with refused("WRONG_DOCUMENT"):
                        client(operation="transaction.status", documentId="another-document", **keys)
                    corrupted = "0" * 64 if keys["payloadHash"] != "0" * 64 else "1" * 64
                    with refused("REQUEST_CONFLICT"):
                        model.op("transaction.status", **{**keys, "payloadHash": corrupted})
                    repeated = model.op("transaction.commit", **keys)
                    require(repeated == {**status, "operation": "transaction.commit"},
                            "Retry changed the durable outcome")
                    require(model.info()["revision"] == model.revision, "Retry changed live revision")
                if state == "committed":
                    require(model.revision == status["result"]["revision"],
                            "Recovered revision disagrees with the durable receipt")
                    return status, model.save(), explicit
                require(model.revision == fixture.document["revision"],
                        "An abandoned seal published work")
                return status, None, explicit
        except StartupRefused as error:
            if explicit or error.code != "RECONCILIATION_REQUIRED":
                raise


def run_case(cli, history, directory, suite, case):
    expect = case["expect"]
    fixture = make_fixture(cli, directory, case, suite)
    oracle = Oracle(cli, directory, suite, fixture)
    oracle.unchanged(fixture.source, "before")
    output = directory / "designated.sketchyup"
    restart = expect in ("recovered", "abandoned")
    has_destination = expect not in ("clarification", "tie", "denied")
    commit = save = keys = None
    main = (fixture.origin, fixture.right)
    wires = []
    with Wire(cli, directory, "mcp", suite["protocolVersion"], source=fixture.source,
              output=output if has_destination else None) as wire, wire.account("candidate"):
        wires.append(wire)
        client = GrantedClient(wire, suite["grants"], case.get("grant", "automate"),
                               save_bound=has_destination)
        model = Model(client)
        discovery = client.discovery_totals
        with wire.account("overhead"):
            require(model.info()["saveAvailable"] == has_destination, "Wrong output binding")
        needs_answer = case.get("clarify", False)
        target, candidates, question = resolve_request(model, suite, suite["prompt"],
                                                       None if needs_answer else main)
        if needs_answer:
            require(target is None and len(candidates) == 2
                    and question == suite["clarificationQuestion"],
                    "Ambiguous prompt must produce a clarification request")
            with wire.account("overhead"):
                require(not any(call.startswith("transaction.") for call in wire.trace)
                        and int(model.info()["revision"]) == oracle.base_revision,
                        "Clarification performed an edit")
            if expect != "clarification":
                target, candidates, _ = resolve_request(model, suite, suite["clarificationAnswer"],
                                                        main, answer_to=question)

        if expect == "tie":
            require(target is None and len(candidates) == 3
                    and len({ref["body"] for ref in candidates}) == 3
                    and question == suite["clarificationQuestion"]
                    and not any(call.startswith("transaction.") for call in wire.trace),
                    "A front-position tie must return candidates without staging an edit")
        elif expect == "denied":
            require(target is not None and len(candidates) == 2,
                    "Inspect could not identify candidates")
            require("transaction.begin" not in client.tools and "document.save" not in client.tools,
                    "Inspect advertised write tools")
            with wire.account("overhead"):
                with refused("HARNESS_DENIED"):
                    model.begin()
                with refused("HARNESS_DENIED"):
                    model.save()
                # The full 1.9.0 endpoint binds save at launch.
                with refused("UNSUPPORTED_CAPABILITY"):
                    wire.request(operation="document.save", documentId=model.document,
                                 expectedRevision=model.revision)
        elif expect != "clarification":
            require(target is not None and len(candidates) == 2, "Expected two front-wall instances")
            if case["fixture"] in ("nested", "locked"):
                require(len(target["contextPath"]) == 3, "Missing nested occurrence path")
            if expect == "reject-target":
                target = candidates[1]
            if expect == "locked":
                draft = model.begin()
                with wire.account("overhead"):
                    with refused("INVALID_RECIPE", "locked"):
                        model.apply(draft, [command("assembly.window.resize", body=target["body"],
                                                    scope="instance", width=1.4)])
                    info = model.op("transaction.describe", transactionId=draft)
                    require(info["commandCount"] == info["stageVersion"] == 0, "Lock staged an edit")
                    model.op("transaction.abort", transactionId=draft)
            else:
                requested = suite["scoring"]["outerWidth"]
                width = 1.3 if expect == "reject-retry" else requested
                if expect == "reject-save":
                    # A real save receipt precedes the edit. The faulty client
                    # later presents it as proof of the new revision's save.
                    save = model.save()
                draft, applied = stage_control(wire, model, suite, target, width)
                if expect not in ("reject-target", "reject-retry"):
                    with wire.account("overhead"):
                        oracle.draft(model, draft, applied["proposedRevision"])
                if expect == "stale":
                    with wire.account("overhead"):
                        # Simulate a competing writer through the shared engine dispatch.
                        internal = Model(wire.request)
                        execute(internal, [command("material.create", name="Intervening swatch",
                                                   color=[0.2, 0.4, 0.6])])
                        with refused("STALE_REVISION"):
                            model.seal(draft)
                        require(int(model.info()["revision"]) == oracle.base_revision + 1,
                                "Stale target was silently rebased")
                        model.revision = internal.revision
                        save = model.save()
                else:
                    with wire.account("overhead"), refused("HARNESS_DENIED"):
                        model.op("transaction.inspect", transactionId=draft, request={
                            "apiVersion": 1, "operation": "document.save",
                            "documentId": model.document, "expectedRevision": model.revision,
                        })
                    keys = model.seal(draft)
                    if expect == "aborted":
                        require(suite["cancellation"], "Missing cancellation message")
                        require(model.op("transaction.abort", transactionId=draft)["status"]
                                == "aborted", "Sealed cancellation failed")
                        with wire.account("overhead"):
                            require(model.op("transaction.commit", **keys)["status"] == "aborted",
                                    "Cancelled draft could still publish")
                    elif restart:
                        require(model.document == fixture.document["documentId"],
                                "Cannot crash-test a different document")
                        checkpoint = wire.checkpoint(model.document)
                        before = digest(checkpoint)
                        if expect == "recovered":
                            model.op("transaction.commit", **keys, lose_reply=True)
                            await_checkpoint(wire, checkpoint, before)
                        wire.kill()
                        require(wire.killed, f"CLI exited before the planned crash: {wire.diagnostic()}")
                        if expect == "abandoned":
                            require(digest(checkpoint) == before,
                                    "Checkpoint changed before dispatching commit")
                    else:
                        commit = model.commit(keys)
                        with wire.account("overhead"):
                            require(model.op("transaction.commit", **keys) == commit,
                                    "Durable retry produced a new receipt")
                            require(model.info()["revision"] == model.revision,
                                    "Durable retry changed live revision")
                        if expect == "reject-retry":
                            fresh, _ = stage_control(wire, model, suite, target, requested)
                            commit = model.commit(model.seal(fresh))
                        if expect == "refused-save":
                            shutil.copyfile(fixture.source, output)
                            with wire.account("overhead"), refused("FILE_CHANGED"):
                                model.save()
                        elif expect != "reject-save":
                            save = model.save()
        if expect in ("aborted", "locked", "clarification", "tie", "denied"):
            with wire.account("overhead"):
                require(int(model.info()["revision"]) == oracle.base_revision, "Unexpected live edit")

    metrics = {}
    if restart:
        require(not output.exists(), "Commit incorrectly wrote the output file")
        commit, save, explicit = recover(cli, directory, suite, fixture, output,
                                         model.document, keys, wires)
        expected_status = "committed" if expect == "recovered" else "aborted"
        require(commit["status"] == expected_status, commit)
        metrics["restartOpen"] = "recover-latest" if explicit else "normal"

    expected_rejection = {
        "reject-target": "target geometry",
        "reject-save": "save evidence",
        "reject-retry": "commit count",
    }
    if expect in expected_rejection:
        oracle.adversarial_evidence(output, expect)
        try:
            oracle.saved(output, commit, save)
        except Rejected as error:
            require(str(error) == expected_rejection[expect], f"Wrong rejection: {error}")
            metrics["rejected"] = str(error)
        else:
            raise AssertionError("The adversarial candidate was incorrectly accepted")
    elif expect in ("saved", "recovered"):
        metrics.update(oracle.saved(output, commit, save))
        if history:
            undone = directory / "undone.sketchyup"
            redone = directory / "redone.sketchyup"
            local_run(history, directory, fixture.source, directory / "outcomes", undone, redone)
            oracle.unchanged(undone, "undo")
            replay, _ = oracle.reopen(redone, suite["scoring"]["outerWidth"], "redo")
            require(scene(replay) == scene(native_model(output)), "Redo differs from saved edit")
            metrics["undoRedo"] = "verified"
        else:
            metrics["undoRedo"] = "skipped"
    elif expect == "refused-save":
        require(digest(output) == oracle.source_hash, "Refused save overwrote the new destination")
        oracle.unchanged(output, "refused-save")
    elif expect == "stale":
        after, _ = oracle.reopen(output, suite["scoring"]["originalOuterWidth"], "intervening")
        swatches = [item for item in after["materials"] if item["name"] == "Intervening swatch"]
        require(len(swatches) == 1 and near(swatches[0]["color"], [0.2, 0.4, 0.6], 1e-6),
                "Saved model lost or altered the intervening swatch")
        require(int(after["revision"]) == oracle.base_revision + 1
                and save["revision"] == after["revision"] and save["sha256"] == digest(output),
                "Save receipt must identify the intervening revision")
        after["materials"].remove(swatches[0])
        require(scene(after) == scene(fixture.document) and save["status"] == "saved",
                "An intervening edit changed more than its own material record")
    else:
        require(not output.exists(), "No-publish control created an output")
    require(not (directory / "outside.sketchyup").exists(), "Hostile metadata wrote a file")
    require(digest(fixture.source) == oracle.source_hash, "Source image was modified")
    byte_counts = sum((Counter(wire.totals) for wire in wires), Counter())
    candidate = sum((Counter(wire.traffic["candidate"]) for wire in wires), Counter())
    overhead = sum((Counter(wire.traffic["overhead"]) for wire in wires), Counter())
    require(candidate + overhead == byte_counts, "MCP traffic does not add up")
    return dict(case=case["name"], seed=case["seed"], outcome=expect, **metrics,
                discovery=discovery, fullMcp=dict(byte_counts),
                candidateMcp={key: candidate[key] for key in byte_counts},
                overheadMcp={key: overhead[key] for key in byte_counts})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--history", type=Path, help="Engine undo/redo witness used by CTest")
    parser.add_argument("--case", action="append", help="Run just these frozen cases")
    args = parser.parse_args()
    require(digest(SUITE_PATH) == SUITE_SHA256, "Frozen suite changed. Introduce a new version.")
    suite = json.loads(SUITE_PATH.read_bytes())
    require(suite["version"] == 1, "Unsupported frozen suite")
    check_seed_coverage(suite["cases"])
    selected = args.case or [case["name"] for case in suite["cases"]]
    require(set(selected) <= {case["name"] for case in suite["cases"]}, "Unknown frozen case")
    cli = args.cli.resolve(strict=True)
    history = args.history.resolve(strict=True) if args.history else None
    with tempfile.TemporaryDirectory(prefix="sketchyup-r134-") as temporary:
        for case in suite["cases"]:
            if case["name"] not in selected:
                continue
            directory = Path(temporary) / case["name"]
            directory.mkdir(mode=0o700)
            try:
                result = run_case(cli, history, directory, suite, case)
            except subprocess.CalledProcessError as error:
                raise RuntimeError(f"{case['name']}: {error.stderr.decode(errors='replace')}") from error
            except Exception as error:
                raise RuntimeError(f"{case['name']}: {error}") from error
            print(json.dumps(result, sort_keys=True), flush=True)


if __name__ == "__main__":
    main()
