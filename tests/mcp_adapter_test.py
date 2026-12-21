"""Replay MCP 2025-11-25 startup and compare the file-server backends over stdio."""

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import selectors
import shutil
import subprocess
import tempfile
import time

from compact_drafts_test import append_args, appended, begin, check_terminal, different_hex, step
from compact_mcp_test import DISCOVERY_BUDGET, META, PROTOCOL, snapshot


ADAPTER = "2025-11-25"
WIRE_BYTES = 66 * 1024
TIMEOUT = 15
CURSOR_INITIALIZE = {
    "protocolVersion": ADAPTER,
    "capabilities": {
        "elicitation": {"form": {}},
        "extensions": {"io.modelcontextprotocol/ui": {"mimeTypes": ["text/html;profile=mcp-app"]}},
    },
    "clientInfo": {"name": "Cursor", "version": "1.0.0"},
}
UNTRUSTED_CAPABILITIES = {
    **CURSOR_INITIALIZE["capabilities"],
    "experimental": {
        "sketchyup": {"profile": "automate", "grants": {"image": True, "save": True, "export": True}},
    },
}


class Connection:
    def __init__(self, process, stderr, adapted):
        self.process = process
        self.stderr = stderr
        self.adapted = adapted
        self.pending = bytearray()
        self.next_id = 1
        self.tools = {}

    def send(self, value):
        raw = value if isinstance(value, bytes) else json.dumps(value, separators=(",", ":")).encode()
        self.process.stdin.write(raw + b"\n")
        self.process.stdin.flush()

    def receive(self):
        deadline = time.monotonic() + TIMEOUT
        with selectors.DefaultSelector() as ready:
            ready.register(self.process.stdout, selectors.EVENT_READ)
            while b"\n" not in self.pending:
                assert ready.select(max(0, deadline - time.monotonic())), "MCP reply timed out"
                chunk = os.read(self.process.stdout.fileno(), 65536)
                if not chunk:
                    self.stderr.seek(0)
                    raise AssertionError(("MCP closed stdout", self.stderr.read()))
                self.pending.extend(chunk)
                assert len(self.pending) <= 1024 * 1024, "MCP reply exceeds 1 MiB"
        raw, _, self.pending = self.pending.partition(b"\n")
        reply = json.loads(raw)
        assert reply["jsonrpc"] == "2.0", reply
        return reply, len(raw) + 1

    def request(self, method, params=None, *, error=None):
        request_id = self.next_id
        self.next_id += 1
        request = {"jsonrpc": "2.0", "id": request_id, "method": method}
        if params is not None:
            request["params"] = params
        self.send(request)
        reply, size = self.receive()
        assert reply.get("id") == request_id, (method, request_id, reply)
        if error is not None:
            assert "result" not in reply and reply["error"]["code"] == error, (method, reply)
            assert reply["error"]["message"], (method, reply)
            return reply["error"], size
        assert "error" not in reply and isinstance(reply["result"], dict), (method, reply)
        return reply["result"], size

    def notify(self, method):
        self.send({"jsonrpc": "2.0", "method": method, "params": {}})

    def rpc(self, method, *, error=None, **params):
        if not self.adapted:
            params = {"_meta": {**META, "io.modelcontextprotocol/clientCapabilities":
                                UNTRUSTED_CAPABILITIES}, **params}
        result, size = self.request(method, params, error=error)
        if error is None:
            if self.adapted:
                assert not {"resultType", "ttlMs", "cacheScope"}.intersection(result), method
                assert "io.modelcontextprotocol/serverInfo" not in result.get("_meta", {}), method
            else:
                assert result["resultType"] == "complete", (method, result)
        return result, size

    def tool_result(self, name, arguments):
        result, _ = self.rpc("tools/call", name=name, arguments=arguments)
        value = result["structuredContent"]
        content, = result["content"]
        assert content["type"] == "text" and json.loads(content["text"]) == value, (name, result)
        return result["isError"], value

    def call(self, name, arguments=None, *, error=None):
        failed, value = self.tool_result(name, {} if arguments is None else arguments)
        assert failed is (error is not None), (name, arguments, value)
        if error is not None:
            assert value["code"] == error and value["message"], (name, arguments, value)
        return value


@contextmanager
def launch(cli, directory, environment, adapted, *args, expected_status=0):
    adapter = ["--mcp-adapter", ADAPTER] if adapted else []
    with tempfile.TemporaryFile() as stderr, subprocess.Popen(
        [cli, "--mcp", *adapter, *args], cwd=directory, env=environment,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=stderr,
    ) as process:
        try:
            connection = Connection(process, stderr, adapted)
            yield connection
            process.stdin.close()
            status = process.wait(timeout=TIMEOUT)
            stderr.seek(0)
            assert status == expected_status, (status, stderr.read())
            assert not connection.pending and not process.stdout.read(), "Unexpected trailing MCP reply"
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=TIMEOUT)


def start(connection, *, compact, probe=False):
    if connection.adapted:
        init = CURSOR_INITIALIZE
        if probe:
            connection.request("tools/list", error=-32600)
            connection.notify("notifications/initialized")
            connection.request("tools/list", error=-32600)
            for field, value in (("clientInfo", []), ("protocolVersion", 17), ("capabilities", [])):
                connection.request("initialize", {**init, field: value}, error=-32602)
            for unsupported in ("2024-11-05", PROTOCOL):
                error, _ = connection.request("initialize", {**init, "protocolVersion": unsupported},
                                              error=-32022)
                assert error["data"] == {"requested": unsupported, "supported": [ADAPTER]}, error
            init = {**init, "capabilities": UNTRUSTED_CAPABILITIES}
        handshake, size = connection.request("initialize", init)
        assert handshake["protocolVersion"] == ADAPTER, handshake
        assert handshake["serverInfo"]["name"] == "sketchyup", handshake
        assert handshake["serverInfo"]["version"], handshake
        assert isinstance(handshake["capabilities"]["tools"], dict), handshake
        if probe:
            connection.request("tools/list", error=-32600)
        connection.notify("notifications/initialized")
        pong, ping_size = connection.request("ping")
        assert pong == {}, pong
        size += ping_size
        if probe:
            connection.request("initialize", init, error=-32600)
            connection.request("tools/list", {"_meta": META}, error=-32602)
    else:
        if probe:
            connection.request("initialize", CURSOR_INITIALIZE, error=-32602)
            connection.request("initialize", {"_meta": META}, error=-32601)
            connection.request("tools/list", error=-32602)
            connection.request("ping", {"_meta": META}, error=-32601)
            error, _ = connection.request("server/discover", {"_meta": {
                **META, "io.modelcontextprotocol/protocolVersion": ADAPTER,
            }}, error=-32022)
            assert error["data"] == {"requested": ADAPTER, "supported": [PROTOCOL]}, error
        discovery, size = connection.rpc("server/discover")
        assert discovery["supportedVersions"] == [PROTOCOL], discovery

    listing, list_size = connection.rpc("tools/list")
    tools = listing["tools"]
    assert "nextCursor" not in listing, listing.keys()
    connection.tools = {tool["name"]: tool for tool in tools}
    assert 0 < len(tools) == len(connection.tools) <= 128, len(tools)
    assert list_size <= 512 * 1024, list_size
    if compact:
        _, summary_size = connection.rpc("tools/call", name="model.summary", arguments={})
        assert size + list_size + summary_size <= DISCOVERY_BUDGET, (size, list_size, summary_size)
    if probe:
        assert connection.rpc("tools/list", cursor="")[0]["tools"] == tools
        for cursor in ("next", 1, None):
            connection.rpc("tools/list", error=-32602, cursor=cursor)
        connection.rpc("tools/call", error=-32602, name="missing.tool", arguments={})
        connection.rpc("tools/call", error=-32602, name=tools[0]["name"], arguments=[])
        connection.rpc("tools/list", error=-32602, profile="automate")
        connection.rpc("missing/method", error=-32601)
        connection.send(b'{"jsonrpc":')
        malformed, _ = connection.receive()
        assert malformed.get("id") is None and malformed["error"]["code"] == -32700, malformed
        connection.send([])
        batch, _ = connection.receive()
        assert batch.get("id") is None and batch["error"]["code"] == -32600, batch
    return tools


def full_call(connection, name, *, state=None, query=False, error=None, **fields):
    arguments = {"apiVersion": 1, "query" if query else "operation": name, **fields}
    if state is not None:
        arguments = {"documentId": state["documentId"], **arguments}
    return connection.call(name, arguments, error=error)


def full_workflow(connection, outcomes, output):
    state = full_call(connection, "session.describe")
    initial = full_call(connection, "entities.query", state=state, query=True,
                        expectedRevision=state["revision"], limit=5)["data"]["total"]
    connection.rpc("tools/call", name="session.describe", arguments={"operation": "document.save"},
                   error=-32602)
    denied = full_call(connection, "transaction.begin", state=state, error="WRONG_DOCUMENT",
                       documentId=different_hex(state["documentId"]), expectedRevision=state["revision"])
    draft = full_call(connection, "transaction.begin", state=state, expectedRevision=state["revision"],
                      history={"taskId": "adapter-parity"})["transactionId"]
    stage = {"transactionId": draft, "expectedVersion": 0, "operationId": "create-face"}
    face = {"command": "geometry.face",
            "loops": [[[2, 0, 0], [3, 0, 0], [3, 1, 0], [2, 1, 0]]]}
    checkpoint = snapshot(outcomes)
    bad = full_call(connection, "transaction.apply", state=state, **stage,
                    commands=[face, {"command": "document.save"}], error="INVALID_REQUEST")
    assert full_call(connection, "transaction.describe", state=state,
                     transactionId=draft)["stageVersion"] == 0
    assert snapshot(outcomes) == checkpoint and not output.exists()
    applied = full_call(connection, "transaction.apply", state=state, **stage, commands=[face])
    replay = full_call(connection, "transaction.apply", state=state, **stage, commands=[face])
    assert applied["stageVersion"] == replay["stageVersion"] == replay["currentVersion"] == 1
    assert replay["replayed"] is True, replay
    nested = full_call(connection, "transaction.inspect", state=state, transactionId=draft,
                       request={"apiVersion": 1, "operation": "document.save"},
                       error="INVALID_REQUEST")
    assert snapshot(outcomes) == checkpoint and not output.exists()
    sealed = full_call(connection, "transaction.preview", state=state, transactionId=draft,
                       expectedVersion=1)
    identity = {key: sealed[key] for key in ("requestId", "payloadHash")}
    committed = full_call(connection, "transaction.commit", state=state, **identity)
    assert committed["status"] == "committed", committed
    checkpoint = snapshot(outcomes)
    assert checkpoint and not output.exists()
    conflict = full_call(connection, "transaction.commit", state=state, error="REQUEST_CONFLICT",
                         requestId=identity["requestId"], payloadHash=different_hex(identity["payloadHash"]))
    assert full_call(connection, "transaction.commit", state=state, **identity) == committed
    assert snapshot(outcomes) == checkpoint
    current = full_call(connection, "session.describe")
    assert int(current["revision"]) == int(state["revision"]) + 1
    published = full_call(connection, "entities.query", state=current, query=True,
                          expectedRevision=current["revision"], limit=5)["data"]["total"]
    assert published == initial + 1, (initial, published)
    saved = full_call(connection, "document.save", state=current, expectedRevision=current["revision"])
    assert saved["status"] == "saved"
    assert saved["sha256"] == hashlib.sha256(output.read_bytes()).hexdigest(), saved
    return identity, committed, current, published, (denied, bad, nested, conflict)


def compact_denials(connection, directory, profile):
    summary = connection.call("model.summary")
    assert summary["profile"] == profile, summary
    assert summary["grants"] == {
        "inspect": True, "automate": profile == "automate",
        "image": False, "save": False, "export": False,
    }, summary
    before = snapshot(directory)
    for name in ("model.save", "model.export", "model.render", "document.save"):
        assert name not in connection.tools, name
        connection.rpc("tools/call", name=name, arguments={}, error=-32602)
    if profile == "inspect":
        connection.rpc("tools/call", name="model.draft_begin", arguments={}, error=-32602)
    inspected = connection.call("model.inspect", {"query": "entities.query", "arguments": {"limit": 5}})
    assert inspected["documentId"] == summary["documentId"], inspected
    nested = connection.call("model.inspect", {
        "query": "document.save", "arguments": {},
    }, error="PERMISSION_DENIED")
    assert nested["path"] == "/query", nested
    foreign = connection.call("model.inspect", {
        "query": "entities.query", "arguments": {}, "documentId": different_hex(summary["documentId"]),
    }, error="WRONG_DOCUMENT")
    assert foreign["path"] == "/documentId", foreign
    assert connection.call("model.summary") == summary
    assert snapshot(directory) == before
    return summary, inspected, nested, foreign


def compact_workflow(connection, base, outcomes):
    draft = begin(connection, base)
    face = step("face", "geometry.face", loops=[[[2, 0, 0], [3, 0, 0], [3, 1, 0], [2, 1, 0]]])
    apply = append_args(draft, 0, "adapter-parity", face)
    checkpoint = snapshot(outcomes)
    denied = connection.call("model.create", {**apply, "steps": [
        face, step("denied", "document.save"),
    ]}, error="PERMISSION_DENIED")
    assert denied["path"] == "/steps/1/input/command", denied
    assert snapshot(outcomes) == checkpoint
    appended(connection, "model.create", apply)
    appended(connection, "model.create", apply, current=1)
    seal = connection.call("model.preview", {"draftHandle": draft, "expectedVersion": 1})
    identity = {key: seal[key] for key in ("documentId", "epoch", "requestId", "payloadHash")}
    committed = connection.call("model.commit", identity)
    assert committed["status"] == "committed", committed
    assert int(committed["result"]["revision"]) == int(base["revision"]) + 1, committed
    checkpoint = snapshot(outcomes)
    conflict = connection.call("model.commit", {
        **identity, "payloadHash": different_hex(identity["payloadHash"]),
    }, error="REQUEST_CONFLICT")
    assert conflict["path"] == "/payloadHash", conflict
    assert connection.call("model.commit", identity) == committed
    assert snapshot(outcomes) == checkpoint
    return identity, committed, (denied, conflict)


def check_rate(connection, compact):
    name, arguments = ("model.summary", {}) if compact else (
        "session.describe", {"apiVersion": 1, "operation": "session.describe"},
    )
    # Allow for replenishment while IPC runs. Assert the failure layer and retry hint.
    for _ in range(160):
        failed, value = connection.tool_result(name, arguments)
        if failed:
            assert value["code"] == "RATE_LIMIT", value
            assert value.get("details", value)["retryAfterMs"] == 500, value
            return value
    raise AssertionError("Tool calls did not reach the shared rate limit")


def check_wire_limit(cli, directory, environment, adapted, args):
    with launch(cli, directory, environment, adapted, *args, expected_status=1) as connection:
        if adapted:
            connection.request("initialize", CURSOR_INITIALIZE)
            connection.notify("notifications/initialized")
        request = {"jsonrpc": "2.0", "id": 100, "method": "tools/list"}
        if not adapted:
            request["params"] = {"_meta": META}
        raw = json.dumps(request, separators=(",", ":")).encode()
        at_limit = raw.ljust(WIRE_BYTES - 1)
        connection.send(at_limit)
        reply, _ = connection.receive()
        assert reply.get("id") == request["id"] and reply["result"]["tools"], reply.keys()
        connection.send(at_limit + b" ")
        error, _ = connection.receive()
        assert error.get("id") is None and error["error"]["code"] == -32603, error
        assert error["error"]["data"]["code"] == "LIMIT_EXCEEDED", error


def exercise(cli, directory, environment, fixture, adapted, profile):
    source = directory / "input.sketchyup"
    shutil.copyfile(fixture, source)
    original = source.read_bytes()
    outcomes, output = directory / "outcomes", directory / "saved.sketchyup"
    args = ["--input", source]
    compact = profile != "full"
    if compact:
        args.extend(("--profile", profile))
    if profile != "inspect":
        args.extend(("--outcomes", outcomes))
    if profile == "full":
        args.extend(("--output", output))
    with launch(cli, directory, environment, adapted, *args) as connection:
        catalog = start(connection, compact=compact, probe=True)
        if compact:
            result = compact_denials(connection, directory, profile)
            if profile == "automate":
                identity, receipt, denials = compact_workflow(connection, result[0], outcomes)
                result = (*result, denials, receipt["result"]["revision"])
        else:
            identity, receipt, state, published, denials = full_workflow(connection, outcomes, output)
            result = (state["documentId"], state["revision"], published, denials)
        rate = check_rate(connection, compact)
    assert source.read_bytes() == original, "MCP modified the input file"

    if profile != "inspect":
        checkpoint = snapshot(outcomes)
        reopen = ["--input", output, "--outcomes", outcomes]
        if compact:
            assert not output.exists()
            target = directory / "model.glb"
            reopen = [*args, "--recover-latest", "--output", output, "--images", "--grant-glb", target]
        with launch(cli, directory, environment, adapted, *reopen) as connection:
            reopened_catalog = start(connection, compact=compact)
            if compact:
                check_terminal(connection, identity, receipt)
                recovered = connection.call("model.summary")
                assert recovered["dirty"] and all(recovered["grants"].values()), recovered
                assert recovered["revision"] == receipt["result"]["revision"], recovered
                assert {"model.render", "model.save", "model.export"} <= connection.tools.keys()
                scope = {
                    "documentId": recovered["documentId"], "expectedRevision": recovered["revision"],
                }
                published = connection.call("model.inspect", {
                    **scope, "query": "entities.query", "arguments": {"limit": 5},
                })["data"]["total"]
                assert published == result[1]["data"]["total"] + 1, published
                wrong_format = connection.call("model.export", {**scope, "format": "sheet-pdf"},
                                               error="PERMISSION_DENIED")
                assert wrong_format["path"] == "/format" and not target.exists(), wrong_format
                connection.call("model.export", {**scope, "format": "glb"})
                assert target.read_bytes().startswith(b"glTF"), target
                saved = connection.call("model.save", scope)
                assert saved["sha256"] == hashlib.sha256(output.read_bytes()).hexdigest(), saved
                result = (*result, reopened_catalog, wrong_format)
            else:
                resumed = full_call(connection, "session.describe")
                assert resumed["revision"] == state["revision"] and not resumed["dirty"], resumed
                reopened = full_call(connection, "entities.query", state=resumed, query=True,
                                     expectedRevision=resumed["revision"], limit=5)
                assert reopened["data"]["total"] == published, reopened
                assert full_call(connection, "transaction.commit", state=resumed, **identity) == receipt
        assert snapshot(outcomes) == checkpoint, "Retry rewrote the outcome store"
        wire_args = ["--input", output, "--outcomes", outcomes]
        if compact:
            wire_args += ["--profile", profile]
    else:
        assert not outcomes.exists() and not output.exists()
        wire_args = args
    check_wire_limit(cli, directory, environment, adapted, wire_args)
    return catalog, result, rate


def check_launch_refusals(cli, directory):
    for args in (
        ("--mcp-adapter", ADAPTER),
        ("--mcp", "--mcp-adapter", PROTOCOL),
        ("--mcp", "--mcp-adapter", ADAPTER, "--mcp-adapter", ADAPTER),
    ):
        reply = subprocess.run([cli, *args], cwd=directory, input=b"", capture_output=True,
                               timeout=TIMEOUT)
        assert reply.returncode != 0 and b"--mcp-adapter" in reply.stderr, (args, reply.stderr)
        assert not reply.stdout, (args, reply.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    cli = parser.parse_args().cli.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/presentation-v30.sketchyup"
    with tempfile.TemporaryDirectory(prefix="mcp-adapter-") as scratch:
        root = Path(scratch)
        check_launch_refusals(cli, root)
        for profile in ("full", "inspect", "automate"):
            results = []
            for adapted in (False, True):
                directory = root / f"{profile}-{ADAPTER if adapted else PROTOCOL}"
                directory.mkdir()
                environment = os.environ.copy()
                for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME",
                            "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "TMPDIR"):
                    path = directory / key.lower()
                    path.mkdir(mode=0o700)
                    environment[key] = str(path)
                results.append(exercise(cli, directory, environment, fixture, adapted, profile))
            native, adapter = results
            assert native[0] == adapter[0], (profile, "Catalogs differ")
            assert native[1:] == adapter[1:], (profile, native[1:], adapter[1:])
            print(f"MCP {profile}: handshake and backend parity verified")


if __name__ == "__main__":
    main()
