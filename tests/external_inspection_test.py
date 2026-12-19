"""Exercise R124–R126 through live offline CLI processes."""
import base64
from contextlib import contextmanager
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

CLI = Path(sys.argv[1]).resolve()
ROOT = Path(__file__).resolve().parents[1]
META = {"io.modelcontextprotocol/protocolVersion": "2026-07-28",
        "io.modelcontextprotocol/clientCapabilities": {}}
TERRAIN = {
    "format": "points", "columns": "XYZ", "units": "m",
    "data": base64.b64encode(
        b"512300 4189200 10\n512310 4189200 11\n512300 4189210 12\n512310 4189210 13\n"
    ).decode(),
}
EMPTY_COUNTS = {"definitions": 0, "materials": 0, "assets": 0}


def run(*args):
    completed = subprocess.run([CLI, *args], capture_output=True, text=True, timeout=25)
    assert completed.returncode == 0, (completed.stdout, completed.stderr)
    return completed.stdout


def script(commands, source=None, dest=None):
    request = Path("commands.json")
    request.write_text(json.dumps(commands))
    args = ["--script", request]
    if source:
        args += ["--input", source]
    if dest:
        args += ["--output", dest]
    return json.loads(run(*args))


def material(name):
    return {"command": "material.create", "name": name, "color": [0.2, 0.4, 0.6]}


class Client:
    def __init__(self, process, mcp):
        self.process = process
        self.mcp = mcp
        self.count = 0
        self.failed = False

    def exchange(self, request):
        self.process.stdin.write(json.dumps(request, separators=(",", ":")) + "\n")
        self.process.stdin.flush()
        response = self.process.stdout.readline()
        assert response, self.process.stderr.read()
        response = json.loads(response)
        assert response["id"] == request["id"], response
        return response

    def rpc(self, method, **params):
        self.count += 1
        return self.exchange({"jsonrpc": "2.0", "id": self.count, "method": method,
                              "params": {"_meta": META, **params}})["result"]

    def call(self, request, error=None):
        if self.mcp:
            reply = self.rpc("tools/call", name=request.get("query", request.get("operation")),
                             arguments=request)
            ok, result = not reply["isError"], reply["structuredContent"]
        else:
            self.count += 1
            reply = self.exchange({"id": str(self.count), "request": request})
            ok = reply["ok"]
            result = reply["result" if ok else "error"]
        self.failed |= not ok
        assert (ok and error is None) or (not ok and result["code"] == error), result
        return result

    def state(self):
        return self.call({"apiVersion": 1, "operation": "session.describe"})

    def query(self, state, name, error=None, **args):
        return self.call(query(state, name, **args), error)

    def operation(self, state, name, error=None, **args):
        return self.call({"apiVersion": 1, "operation": name,
                          "documentId": state["documentId"], **args}, error)

    def begin(self, state):
        return self.operation(state, "transaction.begin",
                              expectedRevision=state["revision"])["transactionId"]

    def apply(self, state, draft, *commands, error=None, version=0, operation_id="edit"):
        return self.operation(state, "transaction.apply", error, transactionId=draft,
                              expectedVersion=version, operationId=operation_id, commands=commands)

    def preview(self, state, draft, version=1):
        return self.operation(state, "transaction.preview", transactionId=draft,
                              expectedVersion=version)

    def commit(self, state, sealed):
        return self.operation(state, "transaction.commit",
                              requestId=sealed["requestId"], payloadHash=sealed["payloadHash"])


def query(state, name, **args):
    return {"apiVersion": 1, "query": name, "documentId": state["documentId"],
            "expectedRevision": state["revision"], **args}


@contextmanager
def client(mode, label, source=None):
    output = label + ".sketchyup"
    args = ["--" + mode, "--outcomes", label + "-outcomes", "--output", output]
    args += ["--input", source] if source else ["--new"]
    with subprocess.Popen([CLI, *args], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        connection = Client(process, mode == "mcp")
        try:
            yield connection, Path(output)
            process.stdin.close()
            assert process.wait(15) == int(connection.failed and not connection.mcp)
            assert process.stderr.read() == ""
        finally:
            if process.poll() is None:
                process.kill()


def check_file_registry():
    core = json.loads(run("--capabilities"))
    session = json.loads(run("--session-capabilities"))
    assert core["inspectionSession"] == session["inspection"]
    assert core["transactions"] == session["transactions"]
    queries = {item["name"] for item in core["inspection"]["queries"]}
    assert {"terrain.inspect_source", "document.unused_records",
            "entity.resolve_body", "document.inventory"} <= queries
    assert queries | {"snapshot.begin", "snapshot.release"} == {
        item["name"] for item in session["inspection"]["queries"]}
    model = ROOT / "tests/fixtures/terrain-dem-v34.sketchyup"
    summary = json.loads(run("--inspect", "document.describe", "--input", model))
    scope = dict(apiVersion=1, documentId=summary["documentId"], expectedRevision=summary["revision"])
    request = Path("query.json")
    for name, args in [("terrain.inspect_source", TERRAIN), ("document.unused_records", {}),
                       ("document.inventory", {"kind": "material"}),
                       ("entities.query", {"kind": "terrain"})]:
        request.write_text(json.dumps(dict(scope, query=name, **args)))
        result = json.loads(run("--inspect-file", request, "--input", model))
        assert result["query"] == name and result["revision"] == summary["revision"]
    terrain, = result["data"]["items"]
    request.write_text(json.dumps(dict(scope, query="entity.resolve_body", body=terrain["ref"]["body"])))
    assert json.loads(run("--inspect-file", request, "--input", model))["data"]["ref"] == terrain["ref"]


def check_terrain(mode):
    demo = ROOT / "tests/fixtures/terrain-dem-v34.sketchyup"
    original = demo.read_bytes()
    script_report = script([{"command": "terrain.inspect_source", **TERRAIN}], demo)
    with client(mode, mode + "-dem", demo) as (connection, _):
        state = connection.state()
        if mode == "mcp":
            tools = connection.rpc("tools/list")
            assert tools["resultType"] == "complete" and "nextCursor" not in tools
            catalog = {tool["name"]: tool for tool in tools["tools"]}
            assert all(catalog[name]["annotations"]["readOnlyHint"] for name in
                       ("terrain.inspect_source", "document.unused_records",
                        "document.inventory", "entity.resolve_body"))
        result = connection.query(state, "terrain.inspect_source", **TERRAIN)
        assert result["data"] == script_report["inspection"]
        assert result["revision"] == script_report["revision"] == state["revision"]
        connection.query(state, "terrain.inspect_source", error="INVALID_REQUEST",
                         **{**TERRAIN, "data": "?!=="})
        malformed = base64.b64encode(b"512300 4189200 10\x00\n").decode()
        refusal = connection.query(state, "terrain.inspect_source", error="INVALID_REQUEST",
                                   **{**TERRAIN, "data": malformed})
        assert "binary data" in refusal["message"]
        connection.query(state, "terrain.inspect_source", error="LIMIT_EXCEEDED",
                         **{**TERRAIN, "data": "AAAA" * 4096})

        terrain = connection.query(state, "entities.query", kind="terrain", recursive=True)["data"]
        assert terrain["total"] == 1 and terrain["items"][0]["name"] == "Terrain"
        ref = terrain["items"][0]["ref"]
        assert terrain["items"][0]["ownerKind"] == "terrain" and ref["contextPath"] == []
        description = connection.query(state, "terrain.describe", body=ref["body"])["data"]
        assert len(description["tiles"]) == 1
        assert connection.state() == state
    assert demo.read_bytes() == original


def check_purge_and_refs(mode, source):
    original = source.read_bytes()
    with client(mode, mode + "-empty") as (connection, _):
        state = connection.state()
        report = connection.query(state, "document.unused_records")["data"]
        dry = script([{"command": "document.purge_unused", "dryRun": True}])[
            "purgeOperations"][0]
        assert report["counts"] == EMPTY_COUNTS and report["items"] == []
        assert all(not dry[kind]["removed"] for kind in EMPTY_COUNTS)
        draft = connection.begin(state)
        refusal = connection.apply(state, draft, {"command": "document.purge_unused"},
                                   error="INVALID_OPERATION")
        assert "document.unused_records" in refusal["message"]
        assert connection.operation(state, "transaction.describe",
                                    transactionId=draft)["stageVersion"] == 0
        assert connection.state() == state

    with client(mode, mode + "-room", source) as (connection, output):
        state = connection.state()
        report = connection.query(state, "document.unused_records")["data"]
        dry = script([{"command": "document.purge_unused", "dryRun": True}], source)[
            "purgeOperations"][0]
        assert report["counts"] == {**EMPTY_COUNTS, "materials": 1}
        swatch, = report["items"]
        assert swatch == {"kind": "material", **dry["materials"]["removed"][0]}
        inventory = connection.query(state, "document.inventory", kind="material")["data"]
        assert any(row["name"] == swatch["name"] and row["ref"] ==
                   {"documentId": state["documentId"], "kind": "material", "id": swatch["id"]}
                   for row in inventory["items"])
        for kind, name in (("tag", "Inspection tag"), ("render_preset", "Inspection preset"),
                           ("camera_path", "Inspection path")):
            record, = connection.query(state, "document.inventory", kind=kind)["data"]["items"]
            assert record["name"] == name and record["ref"]["kind"] == kind
            if kind == "render_preset":
                assert connection.query(state, "render_preset.describe",
                                        preset=record["ref"]["id"])["data"]["name"] == name
            if kind == "camera_path":
                assert connection.query(state, "camera_path.describe",
                                        path=record["ref"]["id"])["data"]["name"] == name
        assert connection.query(state, "document.inventory", kind="definition")["data"]["total"] > 0

        windows = connection.query(state, "entities.query", kind="component",
                                   nameContains="window", recursive=True)["data"]["items"]
        assert len(windows) == 2
        window = windows[0]["ref"]
        resolved = connection.query(state, "entity.resolve_body", body=window["body"])["data"]["ref"]
        assert resolved == window and window["contextPath"]
        connection.query(state, "entity.describe", target=resolved)
        connection.query(state, "entity.describe", error="WRONG_DOCUMENT",
                         target={**resolved, "documentId": "foreign"})
        connection.query(state, "entity.resolve_body", error="INVALID_REQUEST", body=1)
        connection.query(state, "entity.resolve_body", error="INVALID_REQUEST", body="01")
        connection.query({**state, "documentId": "foreign"}, "entity.resolve_body",
                         error="WRONG_DOCUMENT", body=window["body"])

        snapshot = connection.query(state, "snapshot.begin")["snapshotId"]
        targets = connection.query(state, "entities.query", nameContains="Inspection target")["data"]
        target, = targets["items"]
        body = target["ref"]["body"]
        draft = connection.begin(state)
        terrain_read = {"command": "terrain.inspect_source", **TERRAIN}
        purge_read = {"command": "document.purge_unused", "dryRun": True}
        edit_definition = {"command": "component.edit", "definition": windows[0]["definition"],
                           "commands": [terrain_read]}
        edit_instance = {"command": "component.edit_instance", "body": window["body"],
                         "commands": [terrain_read]}
        for commands, query_name in (
                ([terrain_read], "terrain.inspect_source"),
                ([purge_read], "document.unused_records"),
                ([material("Rejected spare"), purge_read], "document.unused_records"),
                ([edit_definition], "terrain.inspect_source"),
                ([edit_instance], "terrain.inspect_source")):
            refusal = connection.apply(state, draft, *commands, error="INVALID_OPERATION")
            assert query_name in refusal["message"]
            unchanged = connection.operation(state, "transaction.describe", transactionId=draft)
            assert unchanged["stageVersion"] == unchanged["commandCount"] == 0
        connection.apply(state, draft, {"command": "material.assign", "body": body,
                                        "material": swatch["id"]}, material("Second spare"))
        proposed = {**state, "revision": str(int(state["revision"]) + 1)}
        request = query(proposed, "document.unused_records")
        staged = connection.operation(state, "transaction.inspect", transactionId=draft,
                                      request=request)
        assert [item["name"] for item in staged["data"]["items"]] == ["Second spare"]
        list_request = query(proposed, "document.inventory", kind="material", limit=1)
        page = connection.operation(state, "transaction.inspect", transactionId=draft,
                                    request=list_request)["data"]
        assert page["nextCursor"]
        old_page = {**list_request, "cursor": page["nextCursor"]}
        for command, query_name in (
                (purge_read, "document.unused_records"),
                (edit_definition, "terrain.inspect_source"),
                (edit_instance, "terrain.inspect_source")):
            refusal = connection.apply(state, draft, command, version=1, operation_id="append",
                                       error="INVALID_OPERATION")
            assert query_name in refusal["message"]
            unchanged = connection.operation(state, "transaction.describe", transactionId=draft)
            assert unchanged["stageVersion"] == 1 and unchanged["commandCount"] == 2
            assert connection.operation(state, "transaction.inspect", transactionId=draft,
                                        request=request)["data"] == staged["data"]
        connection.operation(state, "transaction.inspect", transactionId=draft, request=old_page)

        other = connection.begin(state)
        connection.apply(state, other, material("Other draft"))
        connection.operation(state, "transaction.inspect", error="INVALID_CURSOR",
                             transactionId=other, request=old_page)
        connection.operation(state, "transaction.abort", transactionId=other)

        connection.apply(state, draft, {"command": "tag.create", "name": "Appended tag"},
                         version=1, operation_id="append")
        connection.operation(state, "transaction.inspect", error="INVALID_CURSOR",
                             transactionId=draft, request=old_page)
        revised = connection.operation(state, "transaction.inspect", transactionId=draft,
                                       request=list_request)["data"]
        assert revised["items"] == page["items"] and revised["nextCursor"]
        revised_page = {**list_request, "cursor": revised["nextCursor"]}
        continuation = connection.operation(state, "transaction.inspect", transactionId=draft,
                                            request=revised_page)["data"]
        assert continuation["items"] != revised["items"]
        sealed = connection.preview(state, draft, version=2)
        assert connection.operation(state, "transaction.inspect", transactionId=draft,
                                    request=request)["data"] == staged["data"]
        assert connection.operation(state, "transaction.inspect", transactionId=draft,
                                    request=revised_page)["data"] == continuation
        connection.commit(state, sealed)

        current = connection.state()
        assert current["revision"] == proposed["revision"]
        connection.call(revised_page, error="INVALID_CURSOR")
        connection.query(state, "document.unused_records", error="STALE_REVISION")
        captured = connection.query(state, "document.unused_records", snapshotId=snapshot)
        assert captured["differsFromLiveRevision"] and captured["data"] == report
        connection.query(state, "snapshot.release", snapshotId=snapshot)
        connection.query(state, "entity.resolve_body", error="STALE_REVISION", body=body)
        connection.operation(state, "transaction.begin", error="STALE_REVISION",
                             expectedRevision=state["revision"])
        draft = connection.begin(current)
        connection.apply(current, draft, {"command": "document.purge_unused"})
        sealed = connection.preview(current, draft)
        receipt = connection.commit(current, sealed)
        current = connection.state()
        assert receipt["status"] == "committed"
        removed, = staged["data"]["items"]
        assert {"kind": "material", "id": removed["id"], "action": "removed"} in (
            receipt["result"]["changes"])
        assert receipt["result"]["undo"]["commitRevision"] == current["revision"]
        assert int(current["revision"]) == int(proposed["revision"]) + 1
        rows = connection.query(current, "document.inventory", kind="material")["data"]["items"]
        assert all(row["name"] != "Second spare" for row in rows)
        assert any(row["ref"]["id"] == swatch["id"] for row in rows)
        assert connection.query(current, "document.unused_records")["data"]["items"] == []

        draft = connection.begin(current)
        connection.apply(current, draft, {"command": "geometry.delete", "body": body})
        connection.commit(current, connection.preview(current, draft))
        current = connection.state()
        connection.query(current, "entity.resolve_body", error="NOT_FOUND", body=body)
        connection.query(current, "entity.describe", error="NOT_FOUND", target=target["ref"])
        connection.operation(current, "document.save", expectedRevision=current["revision"])
        assert output.exists()
    assert source.read_bytes() == original


def check_paging(mode, source, names, dry):
    with client(mode, mode + "-large", source) as (connection, _):
        state = connection.state()
        page = connection.query(state, "document.inventory", kind="material", limit=100)["data"]
        assert page["total"] == len(names) and 0 < len(page["items"]) < 100
        assert len(json.dumps(page, separators=(",", ":")).encode()) < 256 * 1024
        cursor = page["nextCursor"]
        connection.query(state, "document.inventory", error="INVALID_CURSOR", kind="tag",
                         cursor=cursor)

        rows = list(page["items"])
        while cursor is not None:
            page = connection.query(state, "document.inventory", kind="material", limit=17,
                                    cursor=cursor)["data"]
            rows += page["items"]
            cursor = page["nextCursor"]
        assert [row["name"] for row in rows] == names
        ids = [int(row["ref"]["id"]) for row in rows]
        assert ids == sorted(set(ids))

        counts = {**EMPTY_COUNTS, "materials": len(names)}
        unused = connection.query(state, "document.unused_records", assets=False,
                                  definitions=False, limit=19)["data"]
        assert unused["counts"] == counts and unused["total"] == len(names)
        assert len(unused["items"]) == 19 and unused["nextCursor"]
        cursor = unused["nextCursor"]
        connection.query(state, "document.unused_records", error="INVALID_CURSOR",
                         assets=True, definitions=False, cursor=cursor)
        candidates = list(unused["items"])
        while cursor is not None:
            unused = connection.query(state, "document.unused_records", assets=False,
                                      definitions=False, limit=17, cursor=cursor)["data"]
            assert unused["counts"] == counts and unused["total"] == len(names)
            candidates += unused["items"]
            cursor = unused["nextCursor"]
        assert candidates == [{"kind": "material", **row} for row in dry["materials"]["removed"]]
        records = connection.query(state, "document.unused_records", materials=False)["data"]
        assert records["counts"] == {**EMPTY_COUNTS, "definitions": 1, "assets": 1}
        assert records["uniqueVerticesFreed"] == dry["definitions"]["uniqueVerticesFreed"] > 0
        assert records["items"] == [
            {"kind": "definition", **dry["definitions"]["removed"][0]},
            {"kind": "asset", **dry["assets"]["removed"][0]},
        ]
        disabled = connection.query(state, "document.unused_records", definitions=False,
                                     materials=False, assets=False)["data"]
        assert disabled["counts"] == EMPTY_COUNTS and disabled["items"] == []
        assert connection.state() == state


def main():
    check_file_registry()
    room = Path("room.sketchyup")
    run("--recipe", ROOT / "examples/room-recipe-v1.json", "--new", "--output", room,
        "--outcomes", "room-outcomes")
    source = Path("preflight.sketchyup")
    intermediate = Path("scenes.sketchyup")
    camera = {"target": [0, 0, 0], "yaw": 0, "pitch": 0, "distance": 10,
              "fieldOfView": 45, "orthographic": False}
    scenes = script([
        {"command": "saved_scene.create", "name": name, "snapshot": {"camera": camera}}
        for name in ("Front", "Side")
    ], room, intermediate)["createdScenes"]
    script([
        material("Unused swatch"),
        {"command": "tag.create", "name": "Inspection tag"},
        {"command": "geometry.face", "name": "Inspection target",
         "loops": [[[20, 20, 0], [21, 20, 0], [21, 21, 0], [20, 21, 0]]]},
        {"command": "render_preset.create", "name": "Inspection preset", "width": 64,
         "height": 64, "samples": 1, "seed": 0, "engine": "cycles"},
        {"command": "camera_path.create", "name": "Inspection path", "keyframes": scenes,
         "timing": {"framesPerSecond": 24, "transitionSteps": 2, "holdSteps": 1}},
    ], intermediate, source)
    names = [f"{index:03d}" + "\\" * 1021 for index in range(110)]
    first, placed, large = (Path(name + ".sketchyup") for name in ("first", "placed", "large"))
    face, = script([material(name) for name in names[:80]] + [
        {"command": "geometry.face", "loops": [[[0, 0, 0], [1, 0, 0], [0, 1, 0]]]},
    ], dest=first)["created"]
    component, = script([material(name) for name in names[80:]] + [
        {"command": "asset.missing", "name": "Unused asset", "mediaType": "application/octet-stream"},
        {"command": "component.create", "name": "Unused definition", "body": face},
    ], first, placed)["componentOperations"]
    script([{"command": "geometry.delete", "body": component["instance"]}], placed, large)
    dry = script([{"command": "document.purge_unused", "dryRun": True}], large)["purgeOperations"][0]
    for mode in ("session", "mcp"):
        check_terrain(mode)
        check_purge_and_refs(mode, source)
        check_paging(mode, large, names, dry)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="sketchyup-external-inspection-") as directory:
        os.chdir(directory)
        os.environ.update(HOME=directory, XDG_CONFIG_HOME=directory + "/config",
                          XDG_CACHE_HOME=directory + "/cache", XDG_DATA_HOME=directory + "/data")
        main()
