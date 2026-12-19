"""Exercise compact MCP discovery and dispatch through the CLI's stdio binding."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import selectors
import shlex
import shutil
import subprocess
import tempfile
import time


PROTOCOL = "2026-07-28"
SCHEMA_DIALECT = "https://json-schema.org/draft/2020-12/schema"
CONTRACT = "sketchyup.org/contract"
META = {
    "io.modelcontextprotocol/protocolVersion": PROTOCOL,
    "io.modelcontextprotocol/clientCapabilities": {},
}
DISCOVERY_BUDGET = 48_408
SEARCH_REPLY_CAP = 128 * 1024
REQUIRED_TOOLS = {"model.summary", "model.inspect", "tools.search", "tools.describe"}
FORBIDDEN = {
    "model.create": {"steps": []},
    "model.draft_begin": {},
    "model.save": {"path": "denied.sketchyup"},
    "model.export": {"path": "denied.glb"},
    "document.save": {"path": "denied.sketchyup"},
    "session.describe": {},
    "view.capture": {},
    "report.schedule": {"action": "save", "name": "Denied", "request": {}},
    "catalog.library": {},
    "catalog.list": {"library": "Denied"},
    "catalog.import": {"library": "Denied"},
    "presentation.describe": {},
    "transaction.apply": {"commands": [{"command": "material.create", "name": "Denied"}]},
    "transaction.inspect": {"request": {"operation": "document.save"}},
    "transaction.status": {"requestId": "1", "payloadHash": "0" * 64},
    "transaction.reconcile": {},
}
ALWAYS_FORBIDDEN = set(FORBIDDEN) - {"model.create", "model.draft_begin"}


def matches(schema, value):
    """Check the assertion keywords used by the compact schemas exercised here."""
    if isinstance(schema, bool):
        return schema
    types = {
        "object": type(value) is dict,
        "array": type(value) is list,
        "string": type(value) is str,
        "integer": type(value) is int,
        "number": type(value) in (int, float),
        "boolean": type(value) is bool,
        "null": value is None,
    }
    declared = schema.get("type", list(types))
    if isinstance(declared, str):
        declared = [declared]
    if not any(types[name] for name in declared):
        return False
    if "const" in schema and value != schema["const"]:
        return False
    if "enum" in schema and value not in schema["enum"]:
        return False
    if types["object"]:
        properties = schema.get("properties", {})
        if not set(schema.get("required", ())) <= value.keys():
            return False
        if any(key in value and not set(required) <= value.keys()
               for key, required in schema.get("dependentRequired", {}).items()):
            return False
        if not all(matches(properties.get(key, schema.get("additionalProperties", True)), item)
                   for key, item in value.items()):
            return False
    if types["array"]:
        if not schema.get("minItems", 0) <= len(value) <= schema.get("maxItems", len(value)):
            return False
        if not all(matches(schema.get("items", True), item) for item in value):
            return False
    if types["string"]:
        if not schema.get("minLength", 0) <= len(value) <= schema.get("maxLength", len(value)):
            return False
        if "pattern" in schema and not re.search(schema["pattern"], value):
            return False
    if types["number"] and not schema.get("minimum", value) <= value <= schema.get("maximum", value):
        return False
    if "allOf" in schema and not all(matches(part, value) for part in schema["allOf"]):
        return False
    if "anyOf" in schema and not any(matches(part, value) for part in schema["anyOf"]):
        return False
    if "oneOf" in schema and sum(matches(part, value) for part in schema["oneOf"]) != 1:
        return False
    return "not" not in schema or not matches(schema["not"], value)


def output_schemas(entry):
    success = entry["outputSchema"]
    error = entry["_meta"][CONTRACT]["errorOutputSchema"]
    assert success["$schema"] == error["$schema"] == SCHEMA_DIALECT, entry
    assert success["type"] == error["type"] == "object", entry
    assert error["additionalProperties"] is False, error
    return success, error


def check_output(entry, value, *, failed=False):
    success, error = output_schemas(entry)
    assert matches(success, value) is (not failed), (entry["name"], value, success)
    assert matches(error, value) is failed, (entry["name"], value, error)


class Client:
    def __init__(self, process, stderr):
        self.process = process
        self.stderr = stderr
        self.pending = bytearray()
        self.next_id = 10
        self.tools = {}
        self.metadata = META

    def exchange(self, method, params, request_id=None):
        if request_id is None:
            request_id = self.next_id
            self.next_id += 1
        request = {"jsonrpc": "2.0", "id": request_id, "method": method,
                   "params": {"_meta": self.metadata, **params}}
        self.process.stdin.write(json.dumps(request, separators=(",", ":")).encode() + b"\n")
        self.process.stdin.flush()
        deadline = time.monotonic() + 15
        with selectors.DefaultSelector() as ready:
            ready.register(self.process.stdout, selectors.EVENT_READ)
            while b"\n" not in self.pending:
                assert ready.select(max(0, deadline - time.monotonic())), ("MCP timeout", request)
                chunk = os.read(self.process.stdout.fileno(), 65536)
                if not chunk:
                    self.stderr.seek(0)
                    raise AssertionError(("MCP closed stdout", request, self.stderr.read()))
                self.pending.extend(chunk)
                assert len(self.pending) <= 1024 * 1024, ("Oversized MCP reply", request)
        raw, _, self.pending = self.pending.partition(b"\n")
        reply = json.loads(raw)
        assert reply["jsonrpc"] == "2.0" and reply["id"] == request_id, (request, reply)
        return reply, len(raw) + 1

    def rpc(self, method, *, request_id=None, error=None, **params):
        reply, size = self.exchange(method, params, request_id)
        if error is not None:
            assert "result" not in reply and reply["error"]["code"] == error, (method, params, reply)
            return reply["error"], size
        assert "error" not in reply and reply["result"]["resultType"] == "complete", (method, reply)
        return reply["result"], size

    def call(self, name, arguments=None, *, error=None, path=None):
        reply, size = self.rpc("tools/call", name=name, arguments=arguments or {})
        assert reply["isError"] is (error is not None), (name, arguments, reply)
        value = reply["structuredContent"]
        content, = reply["content"]
        assert content["type"] == "text" and json.loads(content["text"]) == value, reply
        check_output(self.tools[name], value, failed=error is not None)
        if error is not None:
            assert value["code"] == error and value["message"], (name, arguments, value)
            if path is not None:
                assert value["path"] == path, (name, arguments, value)
            assert value["effects"] == {
                "evaluation": "not_started", "draft": "unchanged",
                "publication": "unchanged", "outcome": "unchanged",
            }, value
            _, schema = output_schemas(self.tools[name])
            for field in ("code", "message", "path", "effects", "details"):
                assert not matches(schema, {key: item for key, item in value.items() if key != field})
            assert not matches(schema, {**value, "unexpected": True})
        if name == "tools.search":
            assert size <= SEARCH_REPLY_CAP, size
        return value, size


@contextmanager
def client(cli, directory, environment, *args):
    with tempfile.TemporaryFile() as stderr, subprocess.Popen(
        [cli, "--mcp", *args], cwd=directory, env=environment, stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=stderr,
    ) as process:
        try:
            yield Client(process, stderr)
            process.stdin.close()
            status = process.wait(timeout=15)
            stderr.seek(0)
            assert status == 0, stderr.read()
        finally:
            if process.poll() is None:
                process.kill()


def load_catalog(connection, *, request_id=None, save=False):
    listing, size = connection.rpc("tools/list", request_id=request_id)
    assert "nextCursor" not in listing, listing
    connection.tools = {tool["name"]: tool for tool in listing["tools"]}
    assert len(connection.tools) == len(listing["tools"]), listing
    assert REQUIRED_TOOLS <= connection.tools.keys(), connection.tools.keys()
    forbidden = ALWAYS_FORBIDDEN - ({"model.save"} if save else set())
    assert not forbidden.intersection(connection.tools), connection.tools.keys()
    assert ("model.save" in connection.tools) is save, connection.tools.keys()
    for tool in connection.tools.values():
        assert tool["description"] and tool["inputSchema"]["type"] == "object", tool
        output_schemas(tool)
    return size


def check_discovery(connection):
    startup = load_catalog(connection, request_id=3)
    discovery, discovery_size = connection.rpc("server/discover", request_id=1)
    assert PROTOCOL in discovery["supportedVersions"], discovery
    assert not set(FORBIDDEN).intersection(connection.tools), connection.tools.keys()
    assert "session.describe" not in discovery["instructions"], discovery
    for method in ("tools/list", "resources/list", "resources/templates/list"):
        listing, _ = connection.rpc(method, cursor="")
        assert "nextCursor" not in listing, listing
        if method == "tools/list":
            assert listing["tools"] == list(connection.tools.values()), listing
        for cursor in ("continuation", 0, None):
            connection.rpc(method, cursor=cursor, error=-32602)

    summary, summary_size = connection.call("model.summary")
    assert re.fullmatch(r"[0-9a-f]{32}", summary["documentId"]), summary
    check_profile_schemas(connection, summary)
    assert re.fullmatch(r"0|[1-9][0-9]*", summary["revision"]), summary

    found, search_size = connection.call("tools.search", {"text": "entities.query", "kind": "query"})
    entities = next(item for item in found["items"] if item["name"] == "entities.query")
    assert entities["kind"] == "query" and entities["parent"] == "model.inspect" and entities["description"]
    assert not {"inputSchema", "outputSchema", "_meta", "example"}.intersection(entities), entities

    described, lookup_size = connection.call("tools.describe", {"name": "entities.query"})
    for key in ("name", "kind", "description", "parent"):
        assert described[key] == entities[key], described
    example = described["example"]
    assert example["query"] == "entities.query" and isinstance(example["arguments"], dict), example
    assert matches(connection.tools["model.inspect"]["inputSchema"], example), example
    assert matches(described["inputSchema"], example), described
    inspected, _ = connection.call("model.inspect", example)
    assert inspected["query"] == example["query"], inspected
    assert inspected["documentId"] == summary["documentId"], inspected
    assert inspected["revision"] == summary["revision"], inspected
    check_output(described, inspected)
    assert not matches(described["outputSchema"], {**inspected, "query": "document.describe"})

    bounded = {"query": "entities.query", "arguments": {"limit": 1},
               "documentId": summary["documentId"], "expectedRevision": summary["revision"]}
    result, _ = connection.call("model.inspect", bounded)
    item, = result["data"]["items"]
    assert item["name"] == "Face" and result["data"]["total"] == 1, result
    wrong_id = "f" * 32
    wrong_document, _ = connection.call("model.inspect", {**bounded, "documentId": wrong_id},
                                        error="WRONG_DOCUMENT", path="/documentId")
    check_output(described, wrong_document, failed=True)
    stale_revision = str(int(summary["revision"]) + 1)
    connection.call("model.inspect", {**bounded, "expectedRevision": stale_revision},
                    error="STALE_REVISION", path="/expectedRevision")
    for name in sorted(REQUIRED_TOOLS):
        described, _ = connection.call("tools.describe", {"name": name})
        assert described["name"] == name and described["kind"] == "tool", described
        assert "parent" not in described, described
        assert matches(described["inputSchema"], described["example"]), described
        result, _ = connection.call(name, described["example"])
        assert output_schemas(described) == output_schemas(connection.tools[name]), described
        check_output(described, result)

    total = startup + discovery_size + summary_size + search_size + lookup_size
    print(f"Compact MCP LF-framed bytes: tools/list={startup}, server/discover={discovery_size}, "
          f"summary={summary_size}, startup={startup + discovery_size + summary_size}, "
          f"search={search_size}, describe={lookup_size}, total={total}")
    assert total <= DISCOVERY_BUDGET, (total, DISCOVERY_BUDGET)
    return summary


def check_profile_schemas(connection, summary):
    summary_schema, _ = output_schemas(connection.tools["model.summary"])
    for grant, enabled in summary["grants"].items():
        wrong = {**summary, "grants": {**summary["grants"], grant: not enabled}}
        assert not matches(summary_schema, wrong), (grant, summary_schema)
    if summary["profile"] == "automate":
        assert summary["epoch"] == "1", summary
        changed_epoch = {key: value for key, value in summary.items() if key != "epoch"}
    else:
        assert "epoch" not in summary, summary
        changed_epoch = {**summary, "epoch": "1"}
    assert not matches(summary_schema, changed_epoch), summary_schema

    search = connection.tools["tools.search"]
    arguments = {"kind": "command"}
    result = {"items": [{"name": "geometry.face", "description": "Create a face", **arguments}]}
    automate = summary["grants"]["automate"]
    assert matches(search["inputSchema"], arguments) is automate, search
    assert matches(search["outputSchema"], result) is automate, search
    if automate:
        found, _ = connection.call("tools.search", arguments)
        assert found["items"] and all(item["kind"] == "command" for item in found["items"]), found
    else:
        connection.call("tools.search", arguments, error="INVALID_REQUEST", path="/kind")


def check_search(connection):
    full, _ = connection.call("tools.search", {"kind": "query", "limit": 100})
    query_names = [item["name"] for item in full["items"]]
    assert len(query_names) >= 2 and len(set(query_names)) == len(query_names), full
    assert all(item["kind"] == "query" and item["parent"] == "model.inspect"
               and item["description"] for item in full["items"]), full
    assert "nextCursor" not in full and not set(query_names).intersection(FORBIDDEN), full
    assert query_names == sorted(query_names), full
    tools, _ = connection.call("tools.search", {"kind": "tool", "limit": 100})
    assert {item["name"] for item in tools["items"]} == connection.tools.keys(), tools

    query = {"kind": "query", "limit": 1}
    initial, _ = connection.call("tools.search", query)
    token = initial["nextCursor"]
    assert isinstance(token, str) and 0 < len(token.encode()) <= 256, initial
    continuation = dict(query, cursor=token)
    second, _ = connection.call("tools.search", continuation)
    replay, _ = connection.call("tools.search", continuation)
    assert second == replay and second["items"] != initial["items"], (initial, second, replay)
    assert initial["items"] + second["items"] == full["items"][:2], (initial, second, full)
    walking = {"kind": "query", "limit": 7}
    items = []
    while True:
        page, _ = connection.call("tools.search", walking)
        assert 0 < len(page["items"]) <= walking["limit"], page
        items.extend(page["items"])
        assert items == full["items"][:len(items)], page
        if "nextCursor" not in page:
            break
        walking["cursor"] = page["nextCursor"]
    assert items == full["items"], items

    for invalid in (dict(continuation, kind="tool"), dict(continuation, text="entities"),
                    dict(continuation, limit=2), dict(continuation, cursor=""),
                    dict(continuation, cursor="é" * 129), dict(continuation, cursor="unknown"),
                    dict(continuation, cursor=2)):
        connection.call("tools.search", invalid, error="INVALID_CURSOR", path="/cursor")
    for limit in (0, 101):
        connection.call("tools.search", {"limit": limit}, error="INVALID_REQUEST", path="/limit")
    return continuation


def check_denials(connection, forbidden):
    presentation = {}
    for kind, name, field in (("camera_path", "Tour", "path"),
                              ("render_preset", "Final", "presets")):
        inventory, _ = connection.call(
            "model.inspect", {"query": "document.inventory", "arguments": {"kind": kind}}
        )
        record, = (item for item in inventory["data"]["items"] if item["name"] == name)
        identity = record["ref"]["id"]
        presentation[field] = identity if field == "path" else [identity]
    presentation["video"] = True

    for name in sorted(forbidden | {"unknown.tool"}):
        arguments = presentation if name == "presentation.describe" else FORBIDDEN.get(name, {})
        connection.rpc("tools/call", name=name, arguments=arguments, error=-32602)
        connection.call("tools.describe", {"name": name}, error="UNSUPPORTED_CAPABILITY", path="/name")
        connection.call("model.inspect", {"query": name, "arguments": arguments},
                        error="PERMISSION_DENIED", path="/query")
    connection.call("model.inspect", {"query": "entities.query", "arguments": {"limit": "one"}},
                    error="INVALID_REQUEST", path="/arguments/limit")
    for limit in (0, 101):
        connection.call("model.inspect", {"query": "entities.query", "arguments": {"limit": limit}},
                        error="INVALID_REQUEST", path="/arguments/limit")
    connection.call("model.inspect", {"query": "entity.describe"},
                    error="INVALID_REQUEST", path="/arguments")
    connection.call("model.inspect", {"query": "entity.describe", "arguments": {}},
                    error="INVALID_REQUEST", path="/arguments/target")
    # Reject a mixed discriminator with a path to the object containing the unknown key.
    connection.call("model.inspect", {"query": "entities.query", "arguments": {
        "limit": 1, "operation": "document.save",
    }}, error="INVALID_REQUEST", path="/arguments")
    report, _ = connection.call("tools.describe", {"name": "report.run"})
    for selection in (True, False):
        arguments = {"query": "report.run", "arguments": {
            "request": {"filters": {"selection": selection}},
        }}
        assert not matches(report["inputSchema"], arguments), report
        result, _ = connection.call("model.inspect", arguments, error="PERMISSION_DENIED",
                                    path="/arguments/request/filters/selection")
        check_output(report, result, failed=True)


def snapshot(directory):
    return {path.relative_to(directory): path.read_bytes() if path.is_file() else None
            for path in directory.rglob("*")}


def check_launch_denials(cli, directory, environment, source):
    for profile, args in (
        ("inspect", ["--new", "--output", "new.sketchyup"]),
        ("inspect", ["--input", "missing.sketchyup"]),
        ("inspect", ["--input", source, "--output", "denied.sketchyup"]),
        ("inspect", ["--input", source, "--output", "new-output.sketchyup"]),
        ("inspect", ["--input", source, "--outcomes", "denied-outcomes"]),
        ("inspect", ["--input", source, "--recover-latest"]),
        ("automate", ["--input", source]),
        ("automate", ["--input", source, "--outcomes", "denied-outcomes", "--output", ""]),
    ):
        rejected = subprocess.run([cli, "--mcp", "--profile", profile, *args],
                                  cwd=directory, env=environment, input=b"", capture_output=True,
                                  timeout=15)
        assert rejected.returncode != 0, (profile, args, rejected.stdout, rejected.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    cli = args.cli.resolve()
    fixture = args.root.resolve() / "tests/fixtures/presentation-v30.sketchyup"
    with tempfile.TemporaryDirectory(prefix="compact-mcp-") as scratch:
        directory = Path(scratch)
        source = directory / "model.sketchyup"
        shutil.copyfile(fixture, source)
        output = directory / "denied.sketchyup"
        output.write_bytes(b"native output sentinel\n")
        environment = os.environ.copy()
        for key, name in (("HOME", "home"), ("XDG_DATA_HOME", "data"),
                          ("XDG_CONFIG_HOME", "config"), ("XDG_CACHE_HOME", "cache"),
                          ("XDG_STATE_HOME", "state"), ("XDG_RUNTIME_DIR", "runtime"),
                          ("TMPDIR", "tmp")):
            path = directory / name
            path.mkdir(mode=0o700)
            environment[key] = str(path)
        app_data = Path(environment["XDG_DATA_HOME"]) / "SketchyUp" / "SketchyUp"
        catalog_library = app_data / "catalogs"
        catalog_library.mkdir(parents=True)
        (catalog_library / "Denied.sketchycat").write_bytes(b"local catalog sentinel\n")
        (app_data / "report-schedules.json").write_bytes(b'{"storeVersion":1,"documents":[]}\n')

        bin_dir = directory / "bin"
        bin_dir.mkdir()
        blender = bin_dir / "blender"
        marker = shlex.quote(str(directory / "blender-invoked"))
        blender.write_text(f"#!/bin/sh\nprintf 'invoked\\n' > {marker}\nexit 1\n")
        blender.chmod(0o755)
        environment["PATH"] = os.pathsep.join((str(bin_dir), environment.get("PATH", os.defpath)))

        before = snapshot(directory)
        check_launch_denials(cli, directory, environment, source)
        inspect = ("--profile", "inspect", "--input", source)
        with client(cli, directory, environment, *inspect) as connection:
            summary = check_discovery(connection)
            assert summary["profile"] == "inspect", summary
            assert summary["grants"] == {"inspect": True, "automate": False, "image": False,
                                         "save": False, "export": False}, summary
            cursor = check_search(connection)
            draft_query = {"query": "entities.query", "arguments": {"limit": 1},
                           "draftHandle": "d_foreign", "expectedVersion": 0}
            assert not matches(connection.tools["model.inspect"]["inputSchema"], draft_query)
            connection.call("model.inspect", draft_query, error="INVALID_REQUEST", path="")
            connection.metadata = {**META, "io.modelcontextprotocol/clientCapabilities": {
                "experimental": {"sketchyup": {"profile": "automate", "grants": {
                    "image": True, "save": True, "export": True,
                }}},
            }}
            check_denials(connection, set(FORBIDDEN))
            assert connection.call("model.summary")[0] == summary
        assert snapshot(directory) == before, "Inspect changed the source or sandbox files"

        with client(cli, directory, environment, *inspect) as reopened:
            load_catalog(reopened)
            reopened.call("tools.search", cursor, error="INVALID_CURSOR")
            assert reopened.call("model.summary")[0]["documentId"] == summary["documentId"]
        assert snapshot(directory) == before, "Reopening Inspect changed the sandbox"

        outcomes = directory / "automate-outcomes"
        automate = ("--profile", "automate", "--input", source, "--outcomes", outcomes)
        with client(cli, directory, environment, *automate) as connection:
            load_catalog(connection)
            connection.call("tools.search", cursor, error="INVALID_CURSOR")
            state, _ = connection.call("model.summary")
            assert state["profile"] == "automate" and state["grants"]["automate"], state
            for grant in ("image", "save", "export"):
                assert state["grants"][grant] is False, state
            check_profile_schemas(connection, state)
            assert outcomes.is_dir(), outcomes
            store = snapshot(outcomes)
            check_denials(connection, ALWAYS_FORBIDDEN)
            assert connection.call("model.summary")[0] == state
            assert snapshot(outcomes) == store, "Denied calls changed the bound outcome store"
        assert {path: data for path, data in snapshot(directory).items()
                if path.parts[0] != outcomes.name} == before, "Automate changed files outside its store"

        with client(cli, directory, environment, *automate, "--output", output) as connection:
            tools_size = load_catalog(connection, request_id=3, save=True)
            _, discovery_size = connection.rpc("server/discover", request_id=1)
            state, summary_size = connection.call("model.summary")
            startup = tools_size + discovery_size + summary_size
            print(f"Compact MCP Automate startup with save: {startup} bytes")
            assert startup <= DISCOVERY_BUDGET, (startup, DISCOVERY_BUDGET)
            _, search_size = connection.call("tools.search", {
                "text": "entities.query", "kind": "query",
            })
            entity_query, describe_size = connection.call("tools.describe", {"name": "entities.query"})
            first_query = {"query": "entities.query", "arguments": {"limit": 1}}
            _, query_size = connection.call("model.inspect", first_query)
            lazy_total = startup + search_size + describe_size + query_size
            print(f"Compact MCP Automate through first lazy inspection: {lazy_total} bytes")
            assert lazy_total <= DISCOVERY_BUDGET, (lazy_total, DISCOVERY_BUDGET)
            assert state["grants"]["save"], state
            check_profile_schemas(connection, state)
            for name in ("model.draft_begin", "model.discard", "model.save"):
                described, _ = connection.call("tools.describe", {"name": name})
                assert output_schemas(described) == output_schemas(connection.tools[name]), described
            scope = {"documentId": state["documentId"], "expectedRevision": state["revision"]}
            draft, _ = connection.call("model.draft_begin", scope)
            draft_scope = {"draftHandle": draft["draftHandle"], "expectedVersion": 0}
            for schema in (connection.tools["model.inspect"]["inputSchema"], entity_query["inputSchema"]):
                assert matches(schema, {**first_query, **draft_scope}), schema
                for key in draft_scope:
                    assert not matches(schema, {**first_query, key: draft_scope[key]}), schema
            for key, missing in (("draftHandle", "expectedVersion"), ("expectedVersion", "draftHandle")):
                connection.call("model.inspect", {**first_query, key: draft_scope[key]},
                                error="INVALID_REQUEST", path="/" + missing)
            for version in (-1, 101, 0.5, "0"):
                connection.call("model.inspect", {**first_query, **draft_scope, "expectedVersion": version},
                                error="INVALID_REQUEST", path="/expectedVersion")
            connection.call("model.inspect", {**first_query, **draft_scope,
                                              "query": "selection.get"},
                            error="PERMISSION_DENIED", path="/query")
            connection.call("model.draft_begin", {**scope, "documentId": "0" * 32},
                            error="WRONG_DOCUMENT", path="/documentId")
            connection.call("model.discard", {"draftHandle": draft["draftHandle"]})
            connection.call("model.discard", {"draftHandle": "foreign"},
                            error="INVALID_HANDLE", path="/draftHandle")
            connection.call("model.save", {}, error="INVALID_REQUEST", path="/documentId")
        assert output.read_bytes() == before[output.relative_to(directory)]


if __name__ == "__main__":
    main()
