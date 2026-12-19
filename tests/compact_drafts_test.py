"""Exercise compact MCP drafts and durable publication through real CLI sessions."""

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time

from compact_mcp_test import Client, check_output


TIMEOUT = 15
IDENTITY = ("documentId", "epoch", "requestId", "payloadHash")
DRAFT_TOOLS = {
    "model.summary", "model.inspect", "model.find", "model.draft_begin", "model.create",
    "model.modify", "model.check", "model.preview", "model.discard", "model.commit",
    "model.status", "model.reconcile",
}
PANEL = {"stepId": "panel", "output": "body"}


@contextmanager
def launch(command, directory, environment, *, save=False):
    with tempfile.TemporaryFile() as stderr, subprocess.Popen(
        command, cwd=directory, env=environment, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=stderr,
    ) as process:
        try:
            connection = Client(process, stderr)
            listing, _ = connection.rpc("tools/list")
            connection.tools = {tool["name"]: tool for tool in listing["tools"]}
            assert DRAFT_TOOLS <= connection.tools.keys(), connection.tools.keys()
            assert ("model.save" in connection.tools) is save, connection.tools.keys()
            yield connection
            if process.returncode != -signal.SIGKILL:
                process.stdin.close()
                status = process.wait(timeout=TIMEOUT)
                stderr.seek(0)
                assert status == 0, stderr.read()
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=TIMEOUT)


def call(connection, name, arguments=None, *, error=None, path=None, evaluated=False):
    envelope, _ = connection.rpc("tools/call", name=name, arguments=arguments or {})
    value = envelope["structuredContent"]
    content, = envelope["content"]
    assert content["type"] == "text" and json.loads(content["text"]) == value, envelope
    check_output(connection.tools[name], value, failed=error is not None)
    assert envelope["isError"] is (error is not None), (name, arguments, value)
    if error is not None:
        assert value["code"] == error and value["message"], (name, arguments, value)
        if path is not None:
            assert value["path"] == path, (name, arguments, value)
        assert value["effects"] == {
            "evaluation": "started" if evaluated else "not_started",
            "draft": "unchanged", "publication": "unchanged", "outcome": "unchanged",
        }, value
    return value


def scope(summary):
    return {"documentId": summary["documentId"], "expectedRevision": summary["revision"]}


def begin(connection, summary, **arguments):
    draft = call(connection, "model.draft_begin", {**scope(summary), **arguments})
    assert draft["status"] == "draft" and draft["stageVersion"] == 0, draft
    assert draft["baseRevision"] == summary["revision"], draft
    return draft["draftHandle"]


def append_args(draft, version, operation, *steps):
    return {"draftHandle": draft, "expectedVersion": version, "operationId": operation,
            "steps": list(steps)}


def step(step_id, command, **fields):
    return {"stepId": step_id, "input": {"command": command, **fields}}


def measurement(step_id, metric, expected):
    return step(step_id, "assert.measurement", body=PANEL, space="world",
                metric=metric, expected=expected, tolerance=0.001)


def appended(connection, name, arguments, *, current=None):
    version = arguments["expectedVersion"] + 1
    receipt = call(connection, name, arguments)
    assert receipt == {
        "status": "draft", "draftHandle": arguments["draftHandle"],
        "operationId": arguments["operationId"], "stageVersion": version,
        "currentVersion": version if current is None else current,
        "replayed": current is not None,
    }, receipt


def inspect(connection, summary, query, **arguments):
    result = call(connection, "model.inspect", {
        **scope(summary), "query": query, "arguments": arguments,
    })
    assert result["query"] == query and result["documentId"] == summary["documentId"], result
    assert result["revision"] == summary["revision"], result
    return result["data"]


def draft_query(draft, version, query="entities.query", **arguments):
    return {"draftHandle": draft, "expectedVersion": version,
            "query": query, "arguments": arguments}


def face_handle(connection):
    found = call(connection, "model.find", {"text": "Face", "limit": 5})
    face, = found["items"]
    assert found["total"] == 1 and face["name"] == "Face", found
    return face["targetHandle"]


def check_panel_draft(connection, base):
    draft = begin(connection, base, ttlSeconds=300, history={"label": "Place panel"})
    live = inspect(connection, base, "entities.query", limit=5)
    initial = call(connection, "model.inspect", draft_query(draft, 0, limit=5))
    assert initial["revision"] == base["revision"] and initial["data"] == live, initial
    create = append_args(
        draft, 0, "create-panel",
        step("panel", "geometry.face", loops=[[[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0]]]),
        measurement("area", "area", 1),
    )
    appended(connection, "model.create", create)
    page = call(connection, "model.inspect", draft_query(draft, 1, limit=1))
    cursor = page["data"]["nextCursor"]
    assert page["data"]["total"] == 2 and cursor, page
    assert page["revision"] != base["revision"], page
    next_page = call(connection, "model.inspect", draft_query(draft, 1, limit=1, cursor=cursor))
    panel, = next_page["data"]["items"]
    assert panel["ref"] != live["items"][0]["ref"], panel
    other = begin(connection, base)
    appended(connection, "model.create", {**create, "draftHandle": other})
    call(connection, "model.inspect", draft_query(other, 1, limit=1, cursor=cursor),
         error="INVALID_CURSOR", path="/arguments/cursor")
    call(connection, "model.discard", {"draftHandle": other})
    resolved = call(connection, "model.inspect", draft_query(
        draft, 1, "entity.resolve_body", body=panel["ref"]["body"]))
    assert resolved["data"]["ref"] == panel["ref"], resolved
    measure = draft_query(draft, 1, "measure.entity", target=resolved["data"]["ref"], space="world")
    pinned = {**measure, "documentId": base["documentId"], "expectedRevision": page["revision"]}
    measured = call(connection, "model.inspect", pinned)
    assert measured["revision"] == page["revision"] and measured["data"]["area"] == 1, measured
    assert draft not in json.dumps(measured), measured
    call(connection, "model.inspect", {**pinned, "expectedRevision": base["revision"]},
         error="STALE_REVISION", path="/expectedRevision")
    call(connection, "model.inspect", {**pinned, "documentId": different_hex(base["documentId"])},
         error="WRONG_DOCUMENT", path="/documentId")
    call(connection, "model.inspect", {**measure, "arguments": {
        **measure["arguments"], "target": {**panel["ref"], "contextPath": [panel["ref"]["body"]]},
    }}, error="CONTEXT_MISMATCH", path="/arguments")
    connection.call("model.inspect", {"query": "entities.query", "arguments": {
        "limit": 1, "cursor": cursor,
    }}, error="INVALID_CURSOR", path="/arguments/cursor")
    assert inspect(connection, base, "entities.query", limit=5) == live
    translate = step("move", "geometry.translate", body=PANEL, delta=[2, 0, 0])
    failed = append_args(draft, 1, "move-panel", translate,
                         measurement("minimum", "minimum", [3, 0, 0]))
    failure = call(connection, "model.modify", failed, error="ASSERTION_FAILED",
                   path="/steps/1/input/expected", evaluated=True)
    details = failure["details"]
    assert details["currentVersion"] == 1, failure
    assert details["actual"] == [2, 0, 0] and details["expected"] == [3, 0, 0], failure
    appended(connection, "model.create", create, current=1)
    # An extra translation would fail the corrected minimum if the failed edit survived.
    corrected = append_args(draft, 1, "move-panel", translate,
                            measurement("minimum", "minimum", [2, 0, 0]))
    appended(connection, "model.modify", corrected)
    call(connection, "model.inspect", draft_query(draft, 1, limit=1, cursor=cursor),
         error="STALE_STAGE_VERSION", path="/expectedVersion")
    call(connection, "model.inspect", draft_query(draft, 2, limit=1, cursor=cursor),
         error="INVALID_CURSOR", path="/arguments/cursor")
    moved = call(connection, "model.inspect", {**measure, "expectedVersion": 2})
    assert moved["data"]["bounds"]["minimum"] == [2, 0, 0], moved
    appended(connection, "model.create", create, current=2)
    conflict = call(connection, "model.create", {**create, "expectedVersion": 2},
                    error="REQUEST_CONFLICT", path="/operationId")
    assert conflict["details"]["currentVersion"] == 2, conflict
    check = append_args(draft, 2, "check-panel", measurement("size", "dimensions", [1, 1, 0]))
    call(connection, "model.check", {**check, "operationId": create["operationId"]},
         error="REQUEST_CONFLICT", path="/operationId")
    stale = call(connection, "model.check", {**check, "expectedVersion": 1},
                 error="STALE_STAGE_VERSION", path="/expectedVersion")
    assert stale["details"]["currentVersion"] == 2, stale
    appended(connection, "model.check", check)
    return draft, create


def seal(connection, base, draft, version):
    arguments = {"draftHandle": draft, "expectedVersion": version}
    result = call(connection, "model.preview", arguments)
    assert result["status"] == "sealed" and result["draftHandle"] == draft, result
    assert result["stageVersion"] == version and result["baseRevision"] == base["revision"], result
    assert result["documentId"] == base["documentId"] and result["epoch"] == base["epoch"], result
    repeated = call(connection, "model.preview", arguments)
    stable = {key: value for key, value in result.items() if key != "expiresInMs"}
    assert {key: repeated[key] for key in stable} == stable, (result, repeated)
    return {key: result[key] for key in IDENTITY}


def check_pending(connection, base, identity):
    pending = {"status": "pending", **identity, "baseRevision": base["revision"]}
    assert call(connection, "model.status", identity) == pending
    return pending


def different_hex(value):
    return ("0" if value[0] != "0" else "1") + value[1:]


def check_wrong_scope(connection, base, identity, other, checkpoint):
    before = checkpoint.read_bytes()
    assert identity["payloadHash"] != other["payloadHash"], (identity, other)
    unused_request = max(int(identity["requestId"]), int(other["requestId"])) + 1
    unknown = {**identity, "requestId": str(unused_request)}
    expected = {
        "status": "unknown", "reconciliationRequired": True,
        **{key: unknown[key] for key in ("documentId", "epoch", "requestId")},
    }
    for name in ("model.status", "model.reconcile", "model.commit", "model.discard"):
        call(connection, name, {**identity, "documentId": different_hex(identity["documentId"])},
             error="WRONG_DOCUMENT", path="/documentId")
        call(connection, name, {**identity, "epoch": str(int(identity["epoch"]) + 1)},
             error="WRONG_EPOCH", path="/epoch")
        call(connection, name, {**identity, "payloadHash": different_hex(identity["payloadHash"])},
             error="REQUEST_CONFLICT", path="/payloadHash")
        call(connection, name, {**identity, "requestId": other["requestId"]},
             error="REQUEST_CONFLICT", path="/payloadHash")
        assert call(connection, name, unknown) == expected
    check_pending(connection, base, identity)
    check_pending(connection, base, other)
    assert checkpoint.read_bytes() == before, "Wrong identities modified the outcome checkpoint"


def check_terminal(connection, identity, receipt):
    for name in ("model.status", "model.reconcile", "model.commit", "model.discard"):
        actual = call(connection, name, identity)
        assert actual == receipt, (name, receipt, actual)


def lose_commit_reply(connection, identity, checkpoint):
    previous = checkpoint.read_bytes()
    request = {
        "jsonrpc": "2.0", "id": connection.next_id, "method": "tools/call",
        "params": {"_meta": connection.metadata, "name": "model.commit", "arguments": identity},
    }
    process = connection.process
    process.stdin.write(json.dumps(request, separators=(",", ":")).encode() + b"\n")
    process.stdin.flush()

    # An atomic checkpoint replacement witnesses the commit without reading its reply.
    deadline = time.monotonic() + TIMEOUT
    while checkpoint.read_bytes() == previous:
        assert process.poll() is None, ("CLI exited before commit", process.returncode)
        if time.monotonic() >= deadline:
            connection.stderr.seek(0)
            raise AssertionError(("No checkpoint replacement after commit", connection.stderr.read()))
        time.sleep(0.01)
    process.kill()
    assert process.wait(timeout=TIMEOUT) == -signal.SIGKILL


def check_published_geometry(connection, summary, original, original_measurement, created):
    bodies = inspect(connection, summary, "entities.query", limit=5)
    assert bodies["total"] == len(bodies["items"]) == 2, bodies
    by_id = {item["ref"]["id"]: item for item in bodies["items"]}
    assert set(by_id) == {original["ref"]["id"], created}, bodies
    assert by_id[original["ref"]["id"]] == original, bodies
    assert inspect(connection, summary, "measure.entity", target=original["ref"],
                   space="world") == original_measurement
    panel = inspect(connection, summary, "measure.entity", target=by_id[created]["ref"], space="world")
    assert panel["area"] == 1, panel
    assert panel["bounds"] == {
        "minimum": [2, 0, 0], "maximum": [3, 1, 0], "dimensions": [1, 1, 0],
    }, panel


def exercise(cli, directory, environment, source, outcomes, output):
    prefix = [cli, "--mcp", "--profile", "automate", "--outcomes", outcomes, "--input"]
    command = [*prefix, source]
    original_bytes = source.read_bytes()
    with launch(command, directory, environment) as connection:
        base = call(connection, "model.summary")
        assert base["profile"] == "automate" and base["grants"]["automate"], base
        assert base["grants"]["save"] is False and base["dirty"] is False, base
        call(connection, "model.draft_begin", {**scope(base), "ttlSeconds": 0},
             error="INVALID_REQUEST", path="/ttlSeconds")
        foreign_draft = begin(connection, base)
        foreign_target = face_handle(connection)
        panel_draft, _ = check_panel_draft(connection, base)
        abandoned = seal(connection, base, panel_draft, 3)
        check_pending(connection, base, abandoned)

    checkpoint = outcomes / f'{base["documentId"]}-{base["epoch"]}' / "OUTCOMES"
    with launch(command, directory, environment) as connection:
        assert call(connection, "model.summary") == base
        lost = call(connection, "model.status", abandoned)
        assert lost["status"] == "aborted" and lost["result"]["reason"] == "STAGING_UNAVAILABLE", lost
        call(connection, "model.discard", {"draftHandle": foreign_draft},
             error="INVALID_HANDLE", path="/draftHandle")
        call(connection, "model.inspect", draft_query(foreign_draft, 0),
             error="INVALID_HANDLE", path="/draftHandle")
        before = inspect(connection, base, "entities.query", limit=5)
        original, = before["items"]
        original_measurement = inspect(connection, base, "measure.entity", target=original["ref"],
                                       space="world")
        short = begin(connection, base, ttlSeconds=2)
        appended(connection, "model.create", append_args(
            short, 0, "temporary", step("material", "material.create", name="Temporary",
                                       color=[0.1, 0.2, 0.3])))
        expired_pair = seal(connection, base, short, 1)
        before_expiry = checkpoint.read_bytes()
        time.sleep(2.05)
        call(connection, "model.inspect", draft_query(short, 1),
             error="TRANSACTION_EXPIRED", path="/draftHandle")
        assert checkpoint.read_bytes() == before_expiry, "Inspect retired an expired proposal"
        draft, create = check_panel_draft(connection, base)
        assert checkpoint.read_bytes() == before_expiry, "Unrelated append changed the journal"
        unsealed = call(connection, "model.inspect", draft_query(draft, 3, limit=1))
        identity = seal(connection, base, draft, 3)
        sealed_checkpoint = checkpoint.read_bytes()
        assert call(connection, "model.inspect", draft_query(draft, 3, limit=1)) == unsealed
        sealed_cursor = unsealed["data"]["nextCursor"]
        assert call(connection, "model.inspect", draft_query(
            draft, 3, limit=1, cursor=sealed_cursor))["data"]["total"] == 2
        assert checkpoint.read_bytes() == sealed_checkpoint, "Inspect changed durable intent"
        # A new seal may create its own intent but cannot retire this one.
        check_pending(connection, base, expired_pair)
        expired = call(connection, "model.reconcile", expired_pair)
        assert expired["status"] == "aborted" and expired["result"]["reason"] == "EXPIRED", expired
        appended(connection, "model.create", create, current=3)
        call(connection, "model.check",
             append_args(draft, 3, "sealed", measurement("sealed", "area", 1)),
             error="SEALED_TRANSACTION", path="/draftHandle")
        pending = check_pending(connection, base, identity)
        assert call(connection, "model.reconcile", identity) == pending

        cancel_draft = begin(connection, base, ttlSeconds=300)
        translate_foreign = append_args(
            cancel_draft, 0, "move-original",
            step("move", "geometry.translate", body={"targetHandle": foreign_target}, delta=[1, 0, 0]),
        )
        call(connection, "model.modify", translate_foreign,
             error="INVALID_HANDLE", path="/steps/0/input/body")
        target = face_handle(connection)
        appended(connection, "model.modify", append_args(
            cancel_draft, 0, "move-original",
            step("move", "geometry.translate", body={"targetHandle": target}, delta=[1, 0, 0]),
        ))
        other = seal(connection, base, cancel_draft, 1)
        check_wrong_scope(connection, base, identity, other, checkpoint)
        aborted = call(connection, "model.discard", other)
        assert aborted == {
            "status": "aborted", **other, "baseRevision": base["revision"],
            "result": {"reason": "CANCELLED"},
        }, aborted
        check_terminal(connection, other, aborted)
        call(connection, "model.inspect", draft_query(cancel_draft, 1),
             error="INVALID_HANDLE", path="/draftHandle")
        check_pending(connection, base, identity)
        assert call(connection, "model.summary") == base
        assert inspect(connection, base, "entities.query", limit=5) == before
        connection.rpc("tools/call", name="model.save", arguments=scope(base), error=-32602)
        assert source.read_bytes() == original_bytes and not output.exists()
        lose_commit_reply(connection, identity, checkpoint)

    assert source.read_bytes() == original_bytes and not output.exists()
    rejected = subprocess.run(command, cwd=directory, env=environment, input=b"",
                              capture_output=True, timeout=TIMEOUT)
    assert rejected.returncode != 0 and b"RECONCILIATION_REQUIRED" in rejected.stderr, rejected

    recovery = [*command, "--output", output, "--recover-latest"]
    with launch(recovery, directory, environment, save=True) as connection:
        recovered = call(connection, "model.summary")
        revision = str(int(base["revision"]) + 1)
        assert recovered["documentId"] == base["documentId"] and recovered["revision"] == revision, recovered
        assert recovered["epoch"] == base["epoch"] and recovered["grants"]["save"], recovered
        assert recovered["dirty"] and not output.exists(), recovered
        call(connection, "model.preview", {"draftHandle": draft, "expectedVersion": 3},
             error="INVALID_HANDLE", path="/draftHandle")
        committed = call(connection, "model.status", identity)
        assert committed["status"] == "committed" and committed["baseRevision"] == base["revision"], committed
        assert {key: committed[key] for key in IDENTITY} == identity, committed
        assert committed["result"]["revision"] == revision, committed
        created, = committed["result"]["created"]
        committed_checkpoint = checkpoint.read_bytes()
        check_terminal(connection, identity, committed)
        check_terminal(connection, other, aborted)
        assert call(connection, "model.summary") == recovered
        assert checkpoint.read_bytes() == committed_checkpoint
        check_published_geometry(connection, recovered, original, original_measurement, created)

        call(connection, "model.save", scope(base), error="STALE_REVISION")
        assert not output.exists(), output
        saved = call(connection, "model.save", scope(recovered))
        assert saved == {
            "status": "saved", "documentId": base["documentId"], "revision": revision,
            "dirty": False, "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
        }, saved
        assert call(connection, "model.summary") == {**recovered, "dirty": False}
        assert call(connection, "model.status", identity) == committed
        assert checkpoint.read_bytes() == committed_checkpoint

    reloading = [*prefix, output]
    with launch(reloading, directory, environment) as connection:
        reloaded = call(connection, "model.summary")
        assert reloaded == {**recovered, "dirty": False,
                            "grants": {**recovered["grants"], "save": False}}, reloaded
        check_terminal(connection, identity, committed)
        check_published_geometry(connection, reloaded, original, original_measurement, created)
    assert source.read_bytes() == original_bytes
    assert checkpoint.read_bytes() == committed_checkpoint


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    fixture = args.root.resolve() / "tests/fixtures/presentation-v30.sketchyup"
    with tempfile.TemporaryDirectory(prefix="compact-drafts-") as scratch:
        directory = Path(scratch)
        source = directory / "model.sketchyup"
        output = directory / "published.sketchyup"
        outcomes = directory / "outcomes"
        shutil.copyfile(fixture, source)
        environment = os.environ.copy()
        for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME",
                    "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "TMPDIR"):
            path = directory / key.lower()
            path.mkdir(mode=0o700)
            environment[key] = str(path)
        exercise(args.cli.resolve(), directory, environment, source, outcomes, output)


if __name__ == "__main__":
    main()
