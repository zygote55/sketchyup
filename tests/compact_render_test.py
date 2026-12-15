"""Exercise the optional compact MCP image grant through real CLI stdio sessions."""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from compact_drafts_test import append_args, appended, begin, different_hex, scope, step
from compact_mcp_test import META, check_output, client, load_catalog, matches


RENDER = "model.render"
PLAN = {"projection": "plan", "width": 160, "height": 96,
        "center": [2, 1, 1], "pixelsPerMetre": 32}
FRONT = {**PLAN, "projection": "front", "style": "technical"}
SECTION = {"projection": "section", "width": 128, "height": 96, "section": "1"}
ENTITY_QUERY = {"query": "entities.query", "arguments": {"limit": 5}}
SOURCE_KEYS = ("documentId", "revision", "draftHandle", "stageVersion")
UNAVAILABLE = {"helper_missing", "sandbox_unavailable"}


def discover(connection, profile, *, images):
    connection.rpc("server/discover")
    load_catalog(connection)
    summary, _ = connection.call("model.summary")
    assert summary["profile"] == profile, summary
    assert summary["grants"]["image"] is images, summary
    found, _ = connection.call("tools.search", {"text": RENDER, "kind": "tool"})
    assert [item["name"] for item in found["items"]] == ([RENDER] if images else []), found
    if images:
        described, _ = connection.call("tools.describe", {"name": RENDER})
        for field in ("inputSchema", "outputSchema"):
            assert described[field] == connection.tools[RENDER][field], described
    else:
        connection.call("tools.describe", {"name": RENDER}, error="UNSUPPORTED_CAPABILITY")
        connection.rpc("tools/call", name=RENDER, arguments={"view": PLAN}, error=-32602)
    return summary


def render_reply(connection, arguments):
    envelope, size = connection.rpc("tools/call", name=RENDER, arguments=arguments)
    assert size <= 1024 * 1024, size
    value = envelope["structuredContent"]
    content, = envelope["content"]
    assert content["type"] == "text" and json.loads(content["text"]) == value
    failed = envelope["isError"]
    check_output(connection.tools[RENDER], value, failed=failed)
    return value, failed


def refuse(connection, arguments, code, *, reason=None, path=None):
    value, failed = render_reply(connection, arguments)
    assert failed and value["code"] == code and value["message"], value
    if reason is not None:
        assert value["details"]["reason"] == reason, value
    if path is not None:
        assert value["path"] == path, value
    assert "data" not in value and "mimeType" not in value, value
    return value


def verify_image(receipt, view, identity):
    returned_identity = {key: receipt[key] for key in SOURCE_KEYS if key in receipt}
    assert returned_identity == identity, returned_identity
    assert receipt["mimeType"] == "image/png"
    assert isinstance(receipt["omissions"], dict)
    assert re.fullmatch(r"[0-9a-f]{64}", receipt["runtimeFingerprint"])
    data = receipt["data"]
    assert len(data) <= 491_520, len(data)
    png = base64.b64decode(data, validate=True)
    assert base64.b64encode(png).decode("ascii") == data
    assert len(png) <= 368_640, len(png)
    assert receipt["sha256"] == hashlib.sha256(png).hexdigest()
    assert png[:16] == b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
    assert struct.unpack_from(">II", png, 16) == (view["width"], view["height"])
    assert png[-12:] == b"\x00\x00\x00\x00IEND\xaeB\x60\x82"
    normalized = receipt["view"]
    for key, expected in view.items():
        assert normalized[key] == expected, (key, normalized)
    assert normalized["style"] == "technical", normalized
    assert normalized["cameraProjection"] == "orthographic", normalized
    scale = view.get("pixelsPerMetre", 32)
    assert normalized["pixelsPerMetre"] == scale, normalized
    assert normalized["widthMetres"] == view["width"] / scale, normalized
    assert normalized["heightMetres"] == view["height"] / scale, normalized
    return receipt["runtimeFingerprint"], receipt["sha256"]


def read_source(connection, source):
    inspected, _ = connection.call("model.inspect", {**ENTITY_QUERY, **source})
    assert inspected["documentId"] == source["documentId"], inspected
    if "expectedRevision" in source:
        assert inspected["revision"] == source["expectedRevision"], inspected
    return inspected


def check_render(connection, source, inspected, view, *, require_images=False):
    value, failed = render_reply(connection, {**source, "view": view})
    if failed:
        assert value["code"] == "RENDER_UNAVAILABLE", value
        reason = value["details"]["reason"]
        assert reason in UNAVAILABLE and value["message"], value
        assert "data" not in value and "mimeType" not in value, value
        assert read_source(connection, source) == inspected
        print(f"Numerical inspection passed after {RENDER} returned {reason}.")
        assert not require_images, value
        return None

    identity = {key: inspected[key] for key in ("documentId", "revision")}
    if "draftHandle" in source:
        identity.update(draftHandle=source["draftHandle"], stageVersion=source["expectedVersion"])
    fingerprint, digest = verify_image(value, view, identity)
    return value["view"], fingerprint, digest


def check_inspect_images(connection, summary, *, require_images):
    source = scope(summary)
    inspected = read_source(connection, source)
    assert inspected["data"]["total"] == 1, inspected
    request = {**source, "view": PLAN}
    schema = connection.tools[RENDER]["inputSchema"]
    assert matches(schema, request)
    assert not matches(schema, {**request, "draftHandle": "d_other", "expectedVersion": 0})
    refuse(connection, {**request, "documentId": different_hex(source["documentId"])},
           "WRONG_DOCUMENT", path="/documentId")
    refuse(connection, {**request, "expectedRevision": str(int(summary["revision"]) + 1)},
           "STALE_REVISION", path="/expectedRevision")
    for field, value in (("width", 0), ("height", 1025), ("width", 1.5)):
        view = {**PLAN, field: value}
        assert not matches(schema, {**request, "view": view})
        refuse(connection, {**request, "view": view}, "LIMIT_EXCEEDED", reason="image_dimensions")
    refuse(connection, {**request, "view": {**PLAN, "style": "photorealistic"}},
           "INVALID_ARGUMENT", reason="unsupported_style")
    refuse(connection, {**request, "view": {**SECTION, "section": "99999"}},
           "INVALID_ARGUMENT", reason="preview_section")

    plan = check_render(connection, source, inspected, PLAN, require_images=require_images)
    if plan is not None:
        view, fingerprint, digest = plan
        assert view["towardEye"] == [0, 0, 1], view
        _, repeated_runtime, repeated_digest = check_render(
            connection, source, inspected, PLAN, require_images=True)
        assert (repeated_runtime, repeated_digest) == (fingerprint, digest)
        front, _, _ = check_render(connection, source, inspected, FRONT, require_images=True)
        assert front["towardEye"] == [0, -1, 0] and front["up"] == [0, 0, 1], front
        section, _, _ = check_render(connection, source, inspected, SECTION, require_images=True)
        assert section["center"] == [1, 0, 0] and section["towardEye"] == [-1, 0, 0], section
        plane, = (plane for plane in section["sections"] if plane["id"] == SECTION["section"])
        assert plane["id"] == "1" and plane["normal"] == [1, 0, 0] and plane["offset"] == -1, plane

    assert read_source(connection, source) == inspected
    assert connection.call("model.summary")[0] == summary


def check_draft_images(connection, summary, *, require_images):
    live = scope(summary)
    inspected_live = read_source(connection, live)
    draft = begin(connection, summary)
    appended(connection, "model.create", append_args(
        draft, 0, "add-panel",
        step("panel", "geometry.face", loops=[[[3, 0, 1], [4, 0, 1], [4, 1, 1], [3, 1, 1]]]),
    ))
    draft_scope = {"documentId": live["documentId"], "draftHandle": draft, "expectedVersion": 1}
    inspected_draft = read_source(connection, draft_scope)
    assert inspected_draft["revision"] != inspected_live["revision"], inspected_draft
    assert inspected_draft["data"]["total"] == inspected_live["data"]["total"] + 1, inspected_draft
    candidate = {**draft_scope, "expectedRevision": inspected_draft["revision"]}
    request = {**candidate, "view": PLAN}
    schema = connection.tools[RENDER]["inputSchema"]
    assert matches(schema, request)
    for missing in ("draftHandle", "expectedVersion"):
        unpaired = {key: value for key, value in request.items() if key != missing}
        assert not matches(schema, unpaired)
        refuse(connection, unpaired, "INVALID_REQUEST", path="/" + missing)
    refuse(connection, {**request, "expectedVersion": 0},
           "STALE_STAGE_VERSION", path="/expectedVersion")
    refuse(connection, {**request, "expectedRevision": live["expectedRevision"]},
           "STALE_REVISION", path="/expectedRevision")

    rendered = check_render(connection, candidate, inspected_draft, PLAN,
                            require_images=require_images)
    if rendered is not None:
        _, live_runtime, live_digest = check_render(
            connection, live, inspected_live, PLAN, require_images=True)
        _, draft_runtime, draft_digest = rendered
        assert live_runtime == draft_runtime and live_digest != draft_digest

    assert read_source(connection, candidate) == inspected_draft
    live_refs = [item["ref"] for item in inspected_live["data"]["items"]]
    panel, = (item["ref"] for item in inspected_draft["data"]["items"] if item["ref"] not in live_refs)
    measurement, _ = connection.call("model.inspect", {
        **candidate, "query": "measure.entity", "arguments": {"target": panel, "space": "world"},
    })
    assert measurement["revision"] == candidate["expectedRevision"], measurement
    assert measurement["data"]["area"] == 1, measurement
    assert read_source(connection, live) == inspected_live
    assert connection.call("model.summary")[0] == summary
    connection.call("model.discard", {"draftHandle": draft})
    refuse(connection, request, "INVALID_HANDLE", path="/draftHandle")


def exercise(cli, directory, environment, source, *, require_images):
    original = source.read_bytes()
    for profile in ("inspect", "automate"):
        args = ["--profile", profile, "--input", source]
        if profile == "automate":
            args.extend(["--outcomes", directory / "outcomes"])

        with client(cli, directory, environment, *args) as connection:
            # A client capability declaration cannot turn on the launch grant.
            connection.metadata = {**META, "io.modelcontextprotocol/clientCapabilities": {
                "experimental": {"sketchyup": {"grants": {"image": True}}},
            }}
            discover(connection, profile, images=False)
            base_tools = set(connection.tools)
        with client(cli, directory, environment, *args, "--images") as connection:
            summary = discover(connection, profile, images=True)
            assert set(connection.tools) == base_tools | {RENDER}, connection.tools.keys()
            if profile == "inspect":
                check_inspect_images(connection, summary, require_images=require_images)
            else:
                check_draft_images(connection, summary, require_images=require_images)

    assert source.read_bytes() == original


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--require-images", action="store_true",
                        help="fail if the optional image runtime is unavailable")
    args = parser.parse_args()
    cli = args.cli.resolve()
    recipe = args.root.resolve() / "examples/section-planes.json"
    with tempfile.TemporaryDirectory(prefix="compact-render-") as scratch:
        directory = Path(scratch)
        source = directory / "model.sketchyup"
        environment = os.environ.copy()
        for key in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM", "QT_QPA_PLATFORMTHEME",
                    "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_PLUGIN_PATH"):
            environment.pop(key, None)
        for key in ("HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME",
                    "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "TMPDIR"):
            path = directory / key.lower()
            path.mkdir(mode=0o700)
            environment[key] = str(path)
        setup = subprocess.run([cli, "--script", recipe, "--output", source], cwd=directory,
                               env=environment, capture_output=True, timeout=15)
        assert setup.returncode == 0, (setup.stdout, setup.stderr)
        exercise(cli, directory, environment, source, require_images=args.require_images)


if __name__ == "__main__":
    main()
