"""Review, commit, save and export a matched room edit through installed CLI stdio."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from compact_drafts_test import append_args, appended, begin, different_hex, scope, seal, step
from compact_mcp_test import META, check_output, client, matches, output_schemas, snapshot
from compact_render_test import render_reply, verify_image
from installed_modeling_test import create_model, run


COMPARE = "proposal.compare"
EXPORT = "model.export"
VIEW = {"projection": "front", "width": 240, "height": 144, "center": [3, 0, 1.4],
        "pixelsPerMetre": 32, "style": "technical"}
UNAVAILABLE = {"helper_missing", "helper_incompatible", "sandbox_unavailable",
               "offscreen_unavailable", "fonts_unavailable"}


def discover(connection, profile, *, image=False, save=False, export=None):
    connection.rpc("server/discover")
    listing, _ = connection.rpc("tools/list")
    connection.tools = {tool["name"]: tool for tool in listing["tools"]}
    assert len(connection.tools) == len(listing["tools"]) and "nextCursor" not in listing
    for tool in connection.tools.values():
        output_schemas(tool)
    summary, _ = connection.call("model.summary")
    assert summary["profile"] == profile and summary["binding"] == "file", summary
    assert summary["grants"] == {
        "inspect": True, "automate": profile == "automate", "image": image,
        "save": save, "export": export is not None,
    }, summary
    for name, granted in ((EXPORT, export is not None), ("model.render", image),
                          ("model.save", save)):
        assert (name in connection.tools) is granted, connection.tools.keys()
        found, _ = connection.call("tools.search", {"text": name, "kind": "tool"})
        assert [item["name"] for item in found["items"]] == ([name] if granted else []), found
        if not granted:
            connection.call("tools.describe", {"name": name}, error="UNSUPPORTED_CAPABILITY")
            connection.rpc("tools/call", name=name, arguments={}, error=-32602)
    if export:
        tool = connection.tools[EXPORT]
        description, _ = connection.call("tools.describe", {"name": EXPORT})
        for field in ("inputSchema", "outputSchema"):
            assert description[field] == tool[field], description
        schema = tool["inputSchema"]
        fields = {"format", "documentId", "expectedRevision"}
        assert set(schema["required"]) == fields and schema["additionalProperties"] is False
        assert set(schema["properties"]) == fields | ({"pageRange", "allowChanged"} if export == "sheet-pdf" else set())
        assert schema["properties"]["format"]["const"] == export
        assert tool["annotations"]["readOnlyHint"] is False
    return summary


def widths(connection, summary):
    windows = {}
    for name in ("Window A", "Window B"):
        found, _ = connection.call("model.find", {
            "frame": {"space": "world"},
            "bounds": {"minimum": [-100] * 3, "maximum": [100] * 3, "relation": "intersects"},
            **scope(summary), "text": name, "filters": {"role": "window", "kind": "component"},
        })
        item, = (item for item in found["items"] if item["name"] == name)
        bounds = item["bounds"]
        windows[name] = item, bounds["maximum"][0] - bounds["minimum"][0]
    return windows


def near(actual, expected):
    assert math.isclose(actual, expected, rel_tol=0, abs_tol=1e-6), (actual, expected)


def compare(connection, request, **arguments):
    reply, _ = connection.call("model.inspect", {**request, "arguments": arguments})
    return reply


def stage_room(connection, base):
    windows = widths(connection, base)
    for _, width in windows.values():
        near(width, 1.2)
    draft = begin(connection, base, history={"label": "Widen Window A to 1.4 m"})
    selected = windows["Window A"][0]
    appended(connection, "model.modify", append_args(
        draft, 0, "widen-window-a",
        step("resize", "assembly.window.resize", body={"targetHandle": selected["targetHandle"]},
             scope="instance", width=1.4),
    ))
    request = {"query": COMPARE, "documentId": base["documentId"],
               "draftHandle": draft, "expectedVersion": 1}
    found, _ = connection.call("tools.search", {"text": COMPARE, "kind": "query"})
    entry, = found["items"]
    assert entry["name"] == COMPARE and entry["parent"] == "model.inspect", entry
    described, _ = connection.call("tools.describe", {"name": COMPARE})
    assert matches(described["inputSchema"], request), described

    for field, missing in (("before", "after"), ("after", "before")):
        connection.call("model.inspect", {**request, "arguments": {field: {}}},
                        error="INVALID_REQUEST", path=f"/arguments/{missing}")
    connection.call("model.inspect", {**request, "arguments": {"limit": 0}},
                    error="INVALID_REQUEST", path="/arguments/limit")
    whole, _ = connection.call("model.inspect", request)
    check_output(described, whole)
    data = whole["data"]
    assert whole["query"] == COMPARE and whole["documentId"] == base["documentId"], whole
    assert data["documentId"] == base["documentId"] and data["beforeRevision"] == base["revision"], data
    assert data["afterRevision"] == whole["revision"] != base["revision"], whole
    assert "views" not in data and 0 < data["changedCount"] < data["total"], data
    assert "nextOffset" not in data and len(data["changes"]) == data["total"], data

    # Normalized views are individually bounded at 24 KiB. Attribution can
    # differ between snapshots and should not change the matched camera.
    view = {"projection": "plan", "cameraProjection": "orthographic", "style": "technical",
            "cameraDepthClipping": False, "retainedHalfSpace": "dot(normal,point)+offset>=0",
            "width": 160, "height": 96, "pixelsPerMetre": 32, "widthMetres": 5,
            "heightMetres": 3, "sections": [], "center": [0, 0, 0], "right": [1, 0, 0],
            "up": [0, 1, 0], "towardEye": [0, 0, 1]}
    before = {"documentId": base["documentId"], "revision": base["revision"],
              "view": {**view, "sourceCredits": ["a" * 100] * 110}}
    after = {"documentId": base["documentId"], "revision": whole["revision"],
             "draftHandle": request["draftHandle"], "stageVersion": 1,
             "view": {**view, "sourceCredits": ["b" * 100] * 110}}
    assert compare(connection, request, before=before, after=after)["data"]["views"]["status"] == "matched"
    connection.call("model.inspect", {**request, "arguments": {
        "before": before, "after": {**after, "view": {**view, "center": [1, 0, 0]}}
    }}, error="VIEW_MISMATCH")
    rows = []
    while len(rows) < data["total"]:
        page = compare(connection, request, offset=len(rows), limit=2)["data"]
        assert page["offset"] == len(rows) and page["limit"] == 2, page
        for field in ("total", "changedCount", "beforeRevision", "afterRevision"):
            assert page[field] == data[field], page
        assert 0 < len(page["changes"]) <= 2, page
        rows.extend(page["changes"])
        if len(rows) < data["total"]:
            assert page["nextOffset"] == len(rows), page
        else:
            assert "nextOffset" not in page, page
    assert rows == data["changes"], rows
    assert sum(row["change"] != "unchanged" for row in rows) == data["changedCount"], rows
    connection.call("model.inspect", {**request, "arguments": {"offset": len(rows) + 1}},
                    error="INVALID_REQUEST")
    connection.call("model.inspect", {**request, "expectedVersion": 0},
                    error="STALE_STAGE_VERSION")
    assert connection.call("model.summary")[0] == base
    return request, whole["revision"], data


def verify_window_changes(rows):
    def row(kind, name):
        result, = (item for item in rows if item["kind"] == kind and item["after"]["name"] == name)
        return result

    selected = row("instance", "Window A")
    sibling = row("instance", "Window B")
    old = selected["before"]["definitionId"]
    new = selected["after"]["definitionId"]
    assert selected["scope"] == "instance" and selected["change"] == "updated", selected
    assert old != new and selected["after"]["uniqueDefinition"] is True, selected
    definition, = (item for item in rows if item["kind"] == "definition" and item["id"] == new)
    assert definition["change"] == "created" and definition["before"] is None, definition
    assert definition["after"]["previousDefinitionId"] == old, definition
    near(definition["after"]["dimensions"]["local"][0], 1.4)
    assert sibling["change"] == "unchanged" and sibling["before"] == sibling["after"], sibling
    assert sibling["after"]["definitionId"] == old, sibling
    for placement, before, after in ((selected, 1.2, 1.4), (sibling, 1.2, 1.2)):
        opening, = (item for item in rows if item["kind"] == "opening" and item["id"] == placement["id"])
        assert opening["scope"] == "host" and opening["change"] == placement["change"], opening
        assert opening["before"]["hostId"] == opening["after"]["hostId"], opening
        for side, width in (("before", before), ("after", after)):
            near(placement[side]["dimensions"]["local"][0], width)
            near(opening[side]["dimensions"]["width"], width)
            near(opening[side]["dimensions"]["height"], 1.0)


def verify_views(connection, base, request, revision, numerical, *, require_images):
    def render(source, view, identity):
        reply, failed = render_reply(connection, {**source, "view": view})
        if failed:
            assert reply["code"] == "RENDER_UNAVAILABLE" and reply["details"]["reason"] in UNAVAILABLE, reply
            assert not require_images, reply
            print(f"Matched-view runtime unavailable ({reply['details']['reason']}); numerical review passed.")
            return None, None
        _, digest = verify_image(reply, view, identity)
        metadata_keys = (*identity, "view")
        return {key: reply[key] for key in metadata_keys}, digest

    document_id = base["documentId"]
    draft = {key: request[key] for key in ("draftHandle", "expectedVersion")}
    identity = {"documentId": document_id, "revision": revision,
                "draftHandle": draft["draftHandle"], "stageVersion": draft["expectedVersion"]}
    candidate = {"documentId": document_id, "expectedRevision": revision, **draft}
    before, before_digest = render(scope(base), VIEW, {"documentId": document_id, "revision": base["revision"]})
    after, after_digest = render(candidate, VIEW, identity)
    if before and after:
        assert before_digest != after_digest, (before, after)
        matched = compare(connection, request, before=before, after=after)["data"]
        assert matched == {**numerical, "views": {"status": "matched"}}, matched
        for key, wrong in (("revision", base["revision"]), ("stageVersion", 0)):
            connection.call("model.inspect", {**request, "arguments": {
                "before": before, "after": {**after, key: wrong},
            }}, error="STALE_SOURCE")
        different, _ = render(candidate, {**VIEW, "pixelsPerMetre": 40}, identity)
        assert different is not None
        connection.call("model.inspect", {**request, "arguments": {"before": before, "after": different}},
                        error="VIEW_MISMATCH")
    assert compare(connection, request)["data"] == numerical
    assert connection.call("model.summary")[0] == base


def check_receipt(receipt, request, path, mime):
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    assert receipt["format"] == request["format"] and receipt["mimeType"] == mime, receipt
    assert receipt["documentId"] == request["documentId"], receipt
    assert receipt["revision"] == request["expectedRevision"], receipt
    assert receipt["bytes"] == len(data) and receipt["sha256"] == digest, receipt
    assert receipt["artifactId"] == "sha256:" + digest and isinstance(receipt["losses"], dict), receipt
    assert "path" not in receipt and "data" not in receipt, receipt
    return data


def verify_glb(data):
    assert struct.unpack_from("<4sII", data) == (b"glTF", 2, len(data))
    json_bytes, json_type = struct.unpack_from("<I4s", data, 12)
    assert json_type == b"JSON" and json_bytes % 4 == 0
    payload = json.loads(data[20:20 + json_bytes])
    assert payload["asset"]["version"] == "2.0" and payload["meshes"], payload
    bin_bytes, bin_type = struct.unpack_from("<I4s", data, 20 + json_bytes)
    assert bin_type == b"BIN\0" and bin_bytes > 0 and 28 + json_bytes + bin_bytes == len(data)


def launch_denials(cli, directory, env, source, outcomes, output, artifacts):
    destination = artifacts / "denied.glb"
    existing = artifacts / "existing.glb"
    existing.write_bytes(b"existing artifact\n")
    dangling = artifacts / "dangling.glb"
    dangling.symlink_to("absent.glb")
    model_link = artifacts / "model-hardlink.glb"
    os.link(source, model_link)
    parent_link = directory / "linked-artifacts"
    parent_link.symlink_to(artifacts, target_is_directory=True)

    def denied(arguments, code, profile="automate"):
        command = [cli, "--mcp", "--profile", profile, "--input", source]
        if profile == "automate":
            command += ["--outcomes", outcomes, "--output", output]
        result = subprocess.run([*command, *arguments], cwd=directory, env=env,
                                input=b"", capture_output=True, timeout=15)
        assert result.returncode != 0 and not result.stdout, result
        failure = json.loads(result.stderr.splitlines()[-1])
        assert failure["code"] == code, (arguments, failure)

    before = snapshot(artifacts)
    denied(["--grant-glb", destination], "INVALID_REQUEST", profile="inspect")
    denied(["--grant-sheet-pdf", destination], "INVALID_REQUEST", profile="inspect")
    denied(["--grant-glb", destination, "--grant-sheet-pdf", artifacts / "denied.pdf"],
           "INVALID_REQUEST")
    denied(["--grant-glb", destination, "--grant-glb", destination], "INVALID_REQUEST")
    for path in (str(output) + ".bak", str(output) + ".automation.lock", outcomes):
        denied(["--grant-glb", path], "INVALID_PATH")
    assert not outcomes.exists(), "Invalid grants created outcome storage"
    for path in (existing, dangling, source, model_link):
        denied(["--grant-glb", path], "FILE_EXISTS")
    for path in (artifacts / "absent" / "mesh.glb", f"{parent_link}/../denied.glb",
                 f"{artifacts}/../{output.name}", f"{artifacts}/../{outcomes.name}/artifact.glb"):
        denied(["--grant-glb", path], "INVALID_PATH")
    assert snapshot(artifacts) == before and dangling.is_symlink()
    assert not output.exists() and not (directory / "denied.glb").exists()
    assert not (outcomes / "artifact.glb").exists()
    for path in (existing, dangling, model_link, parent_link):
        path.unlink()


def export_glb(cli, directory, env, source, outcomes, output, artifacts):
    target = artifacts / "room.glb"
    with client(cli, directory, env, "--profile", "automate", "--input", source,
                "--outcomes", outcomes, "--output", output, "--grant-glb", target) as connection:
        base = discover(connection, "automate", save=True, export="glb")
        request, revision, review = stage_room(connection, base)
        verify_window_changes(review["changes"])
        export_request = {"format": "glb", **scope(base)}
        candidate = {**export_request, "expectedRevision": revision}
        connection.call(EXPORT, candidate, error="STALE_SOURCE", path="/expectedRevision")
        assert not list(artifacts.iterdir()) and not output.exists()
        identity = seal(connection, base, request["draftHandle"], request["expectedVersion"])
        commit, _ = connection.call("model.commit", identity)
        assert commit["status"] == "committed", commit
        committed, _ = connection.call("model.summary")
        assert committed["revision"] == commit["result"]["revision"] != base["revision"], committed
        assert committed["documentId"] == base["documentId"] and committed["dirty"], committed
        valid = {"format": "glb", **scope(committed)}
        schema = connection.tools[EXPORT]["inputSchema"]
        assert matches(schema, valid)
        outcome_before = snapshot(outcomes)
        for arguments, error, path in (
            (export_request, "STALE_SOURCE", "/expectedRevision"),
            ({**valid, "documentId": different_hex(base["documentId"])}, "WRONG_DOCUMENT", "/documentId"),
            ({**valid, "format": "sheet-pdf"}, "PERMISSION_DENIED", "/format"),
            ({**valid, "path": str(artifacts / "ungranted.glb")}, "INVALID_REQUEST", ""),
            ({**valid, "draftHandle": request["draftHandle"]}, "INVALID_REQUEST", ""),
            ({**valid, "pageRange": "A-101"}, "INVALID_REQUEST", ""),
        ):
            if error in ("PERMISSION_DENIED", "INVALID_REQUEST"):
                assert not matches(schema, arguments), arguments
            connection.call(EXPORT, arguments, error=error, path=path)
            assert not list(artifacts.iterdir()) and not output.exists()
        receipt, _ = connection.call(EXPORT, valid)
        data = check_receipt(receipt, valid, target, "model/gltf-binary")
        verify_glb(data)
        connection.call(EXPORT, valid, error="FILE_EXISTS")
        assert snapshot(artifacts) == {Path(target.name): data}
        assert snapshot(outcomes) == outcome_before and not output.exists()
        assert connection.call("model.summary")[0] == committed
        assert connection.call("model.status", identity)[0] == commit
        saved, _ = connection.call("model.save", scope(committed))
        assert saved["status"] == "saved" and saved["revision"] == committed["revision"], saved
        assert saved["sha256"] == hashlib.sha256(output.read_bytes()).hexdigest(), saved
    print(f"Committed room revision {committed['revision']} and verified GLB {receipt['artifactId']}.")
    return committed


def export_pdf(cli, directory, env, output, outcomes, artifacts, committed, *, require_pdf):
    target = artifacts / "room.pdf"
    with client(cli, directory, env, "--profile", "automate", "--input", output,
                "--outcomes", outcomes, "--grant-sheet-pdf", target) as connection:
        base = discover(connection, "automate", export="sheet-pdf")
        assert scope(base) == scope(committed) and not base["dirty"], base
        request = {"format": "sheet-pdf", **scope(base), "pageRange": "A-102"}
        schema = connection.tools[EXPORT]["inputSchema"]
        assert matches(schema, request) and not matches(schema, {**request, "pageRange": ""})
        assert matches(schema, {**request, "allowChanged": True})
        connection.call(EXPORT, {**request, "allowChanged": "true"}, error="INVALID_REQUEST",
                        path="/allowChanged")
        files_before, outcomes_before = snapshot(artifacts), snapshot(outcomes)
        connection.call(EXPORT, {**request, "format": "glb"}, error="PERMISSION_DENIED")
        connection.call(EXPORT, {**request, "pageRange": "missing page"},
                        error="INVALID_REQUEST", path="/pageRange")
        assert snapshot(artifacts) == files_before
        envelope, _ = connection.rpc("tools/call", name=EXPORT, arguments=request)
        receipt = envelope["structuredContent"]
        content, = envelope["content"]
        assert content["type"] == "text" and json.loads(content["text"]) == receipt, envelope
        check_output(connection.tools[EXPORT], receipt, failed=envelope["isError"])
        if envelope["isError"]:
            assert receipt["code"] in {"RENDER_UNAVAILABLE", "RENDER_DISABLED"}, receipt
            assert receipt["details"]["reason"] in UNAVAILABLE, receipt
            assert snapshot(artifacts) == files_before and not require_pdf, receipt
            print(f"Sheet PDF runtime unavailable ({receipt['details']['reason']}); no PDF published.")
        else:
            data = check_receipt(receipt, request, target, "application/pdf")
            assert data.startswith(b"%PDF-") and data.rstrip().endswith(b"%%EOF"), receipt
            assert receipt["pageCount"] == 1, receipt
            connection.call(EXPORT, request, error="FILE_EXISTS")
            assert snapshot(artifacts) == {**files_before, Path(target.name): data}
            print(f"Verified sheet A-102 from room revision {base['revision']} as {receipt['artifactId']}.")
        assert connection.call("model.summary")[0] == base
        assert snapshot(outcomes) == outcomes_before
        reopened = widths(connection, base)
        near(reopened["Window A"][1], 1.4)
        near(reopened["Window B"][1], 1.2)
    return not envelope["isError"]


def check_broken_sheet(cli, directory, env, output, outcomes, artifacts, committed):
    before = snapshot(artifacts)
    with client(cli, directory, env, "--profile", "automate", "--input", output,
                "--outcomes", outcomes, "--grant-sheet-pdf", artifacts / "broken.pdf") as connection:
        base = discover(connection, "automate", export="sheet-pdf")
        assert scope(base) == scope(committed)
        saved_outcomes = snapshot(outcomes)
        failure, _ = connection.call(EXPORT, {"format": "sheet-pdf", **scope(base),
                                              "pageRange": "A-101"}, error="EXPORT_BLOCKED")
        assert failure["details"]["reason"] == "sheet_preflight", failure
        assert failure["details"]["findings"]["viewBroken"] >= 1, failure
        assert connection.call("model.summary")[0] == base
        assert snapshot(outcomes) == saved_outcomes
    assert snapshot(artifacts) == before


def room_with_sheets(cli, directory, env, root):
    room = create_model(directory, env, cli, root / "examples/room-recipe-v1.json", "Original room")

    def apply(source, name, *commands):
        script = directory / f"{name}.json"
        model = directory / f"{name}.sketchyup"
        script.write_text(json.dumps(commands), encoding="utf-8")
        result = run(directory, env, cli, "--input", source, "--script", script, "--output", model)
        return model, json.loads(result.stdout)

    room, result = apply(room, "Room with scene",
                         {"command": "saved_scene.create", "name": "Room elevation", "snapshot": {
                             "camera": {"target": [3, 0, 1.4], "yaw": 0, "pitch": 0, "distance": 8,
                                        "fieldOfView": 45, "orthographic": True}}})
    scene, = result["createdScenes"]
    room, result = apply(room, "Room with sheets", *(
        {"command": "drawing_sheet.create", "name": name, "number": number,
         "paper": {"widthMm": 210, "heightMm": 297}}
        for name, number in (("Room plan", "A-101"), ("Room notes", "A-102"))
    ))
    plan, _ = result["createdDrawingSheets"]
    room, _ = apply(room, "Room with view", {
        "command": "drawing_view.create", "name": "Elevation", "sheet": plan,
        "source": {"kind": "scene", "scene": scene},
        "frame": {"xMm": 20, "yMm": 20, "widthMm": 170, "heightMm": 150}, "scaleDenominator": 50,
    })
    room, _ = apply(room, "Room with broken view", {"command": "saved_scene.delete", "scene": scene})
    return room


def exercise(cli, directory, env, root, *, require_images, require_pdf):
    source = room_with_sheets(cli, directory, env, root)
    original = source.read_bytes()
    output = directory / "Room copy.sketchyup"
    outcomes = directory / "outcomes"
    artifacts = directory / "artifacts"
    artifacts.mkdir()
    launch_denials(cli, directory, env, source, outcomes, output, artifacts)
    with client(cli, directory, env, "--profile", "inspect", "--input", source) as connection:
        connection.metadata = {**META, "io.modelcontextprotocol/clientCapabilities": {
            "experimental": {"sketchyup": {"profile": "automate", "grants": {
                "image": True, "save": True, "export": True,
            }}},
        }}
        base = discover(connection, "inspect")
        connection.rpc("tools/call", name="model.modify", arguments={}, error=-32602)
        connection.call("model.inspect", {"query": COMPARE}, error="PERMISSION_DENIED", path="/query")
        for _, width in widths(connection, base).values():
            near(width, 1.2)

    with client(cli, directory, env, "--profile", "automate", "--input", source,
                "--outcomes", outcomes, "--images") as connection:
        base = discover(connection, "automate", image=True)
        request, revision, numerical = stage_room(connection, base)
        verify_window_changes(numerical["changes"])
        verify_views(connection, base, request, revision, numerical, require_images=require_images)
        connection.call("model.discard", {"draftHandle": request["draftHandle"]})
        assert connection.call("model.summary")[0] == base
    assert not output.exists() and not list(artifacts.iterdir())
    committed = export_glb(cli, directory, env, source, outcomes, output, artifacts)
    saved = output.read_bytes()
    if export_pdf(cli, directory, env, output, outcomes, artifacts, committed, require_pdf=require_pdf):
        check_broken_sheet(cli, directory, env, output, outcomes, artifacts, committed)
    assert source.read_bytes() == original and output.read_bytes() == saved


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--require-images", action="store_true",
                        help="require the optional PNG preview runtime")
    parser.add_argument("--require-pdf", action="store_true",
                        help="require the optional sheet PDF runtime")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="compact-artifacts-") as scratch:
        directory = Path(scratch).resolve()
        environment = {"LANG": "C.UTF-8"}
        for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME",
                    "XDG_RUNTIME_DIR", "TMPDIR", "PATH"):
            path = directory / key.lower()
            path.mkdir(mode=0o700)
            environment[key] = str(path)
        exercise(args.cli.resolve(), directory, environment, args.root.resolve(),
                 require_images=args.require_images, require_pdf=args.require_pdf)


if __name__ == "__main__":
    main()
