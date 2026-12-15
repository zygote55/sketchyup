#!/usr/bin/env python3
"""Exercise the modeling skill against a staged SketchyUp installation."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


# Let the real CLI commit and reply, then disconnect before the client sees
# the reply. Record it independently so recovery can be compared to the commit.
DROP_COMMIT_REPLY = """
import json
from pathlib import Path
import runpy
import sys

from sketchyup_client._transport import Transport, TransportError

fault_receipt = Path(sys.argv.pop(1))
round_trip = Transport._round_trip

def drop_commit_reply(transport, request):
    reply = round_trip(transport, request)
    if json.loads(request)["params"].get("name") == "model.commit":
        outcome = json.loads(reply)["result"]["structuredContent"]
        assert outcome["status"] == "committed", outcome
        fault_receipt.write_text(json.dumps(outcome), encoding="utf-8")
        transport.close()
        raise TransportError("Injected lost commit reply")
    return reply

Transport._round_trip = drop_commit_reply
sys.argv.pop(0)
runpy.run_path(sys.argv[0], run_name="__main__")
"""


def run(work, env, *command, status=0):
    result = subprocess.run(command, cwd=work, env=env, text=True,
                            capture_output=True, timeout=40)
    assert result.returncode == status, (result.args, result.returncode,
                                         result.stdout, result.stderr)
    return result


def create_model(work, env, cli, recipe, name):
    model = work / f"{name}.sketchyup"
    result = run(work, env, cli, "--recipe", recipe, "--new", "--output", model,
                 "--outcomes", work / f"{name} outcomes")
    records = [json.loads(line) for line in result.stdout.splitlines()]
    assert records and all(record["ok"] for record in records), records
    assert model.is_file(), result.stdout
    return model


def check_installation(prefix, work):
    tools = prefix / "lib/sketchyup"
    docs = prefix / "share/doc/sketchyup"
    examples = docs / "examples"
    recipe = examples / "room-recipe-v1.json"
    example = examples / "resize_room_window.py"
    skill = docs / "skills/sketchyup/SKILL.md"
    assert skill.is_file(), f"Missing installed skill: {skill}"

    # Copy the installed CLI without its adjacent workers. The private PATH
    # also makes Blender unavailable even if it is present on the host.
    minimal = work / "Helper free installation"
    cli = minimal / "bin/sketchyup-cli"
    cli.parent.mkdir(parents=True)
    shutil.copy2(prefix / "bin/sketchyup-cli", cli)
    (minimal / "share").symlink_to(prefix / "share", target_is_directory=True)
    empty_path = work / "Empty PATH"
    empty_path.mkdir()
    env = {
        "PATH": str(empty_path), "HOME": str(work), "TMPDIR": str(work),
        "LANG": "C.UTF-8", "PYTHONPATH": str(tools / "python"),
        "PYTHONNOUSERSITE": "1", "XDG_RUNTIME_DIR": str(work),
    }
    python = (sys.executable, "-B", "-S")
    source = create_model(work, env, cli, recipe, "Original room")
    original_bytes = source.read_bytes()
    binding = ("--cli", cli, "--input", source)

    doctor = tools / "sketchyup-mcp-doctor.py"
    report = json.loads(run(work, env, *python, doctor, *binding).stdout)
    assert report["protocolVersion"] == "2026-07-28", report
    assert report["profile"] == "inspect" and report["inspectionQuery"] == "entities.query", report
    assert report["optionalHelpers"] == dict.fromkeys(
        ("blender", "textGeometry", "extensions"), "unavailable"), report
    missing = run(work, env, *python, doctor, "--cli", cli,
                  "--input", work / "Missing model.sketchyup", status=2)
    assert "--input must name a readable model file" in missing.stderr, missing.stderr

    config = tools / "sketchyup-mcp-config.py"
    snippet = json.loads(run(work, env, *python, config, "--client", "claude-code", *binding).stdout)
    assert snippet["mcpServers"]["sketchyup"] == {
        "type": "stdio", "command": str(cli),
        "args": ["--mcp", "--profile", "inspect", "--input", str(source)],
    }, snippet

    # Build an ambiguous synthetic model using the same installed recipe.
    duplicate_recipe = work / "Duplicate room recipe.json"
    document = json.loads(recipe.read_text(encoding="utf-8"))
    steps = document["steps"]
    seal_index = next(index for index, record in enumerate(steps) if record["id"] == "seal")
    seal = steps[seal_index]["request"]
    rename = {
        **seal, "operation": "transaction.apply", "operationId": "duplicate-window-name",
        "commands": [{
            "command": "scene.rename", "name": "Window A",
            "body": {"$ref": "draw#/result/createdIds/recipeOperations/0/windows/1/body"},
        }],
    }
    steps.insert(seal_index, {"id": "rename", "request": rename})
    seal["expectedVersion"] = {"$ref": "rename#/result/stageVersion"}
    duplicate_recipe.write_text(json.dumps(document), encoding="utf-8")
    duplicate = create_model(work, env, cli, duplicate_recipe, "Ambiguous room")
    duplicate_bytes = duplicate.read_bytes()
    output = work / "Resized room.sketchyup"
    identity = work / "Commit identity.json"
    outcomes = work / "Edit outcomes"
    destinations = ("--output", output, "--outcomes", outcomes, "--identity", identity)

    ambiguous = run(work, env, *python, example, "--cli", cli, "--input", duplicate,
                    "--output", output, "--identity", identity,
                    "--outcomes", work / "Ambiguity outcomes", status=1)
    assert "Expected one authored window named 'Window A', found 2" in ambiguous.stderr, ambiguous.stderr
    assert duplicate.read_bytes() == duplicate_bytes
    assert not output.exists() and not identity.exists()

    # Simulate an absent Python binding, then use the installed recipe
    # fallback with a new output and outcome store.
    missing_client = run(work, env, sys.executable, "-I", "-S", "-B", example,
                         *binding, *destinations, status=1)
    assert "No module named 'sketchyup_client'" in missing_client.stderr, missing_client.stderr
    create_model(work, env, cli, examples / "room-window-resize-recipe-v1.json", "Recipe fallback")

    # Run the shipped command normally and verify its success after reopen.
    result = run(work, env, *python, example, *binding, *destinations)
    assert "Window A 1.4 m, Window B 1.2 m" in result.stdout, result.stdout
    assert output.is_file() and source.read_bytes() == original_bytes

    recovered_output = work / "Recovered room.sketchyup"
    recovered_identity = work / "Recovered identity.json"
    recovery_args = (
        *binding, "--output", recovered_output, "--outcomes", work / "Recovery outcomes",
        "--identity", recovered_identity,
    )
    fault_receipt = work / "Dropped reply.json"
    lost = run(work, env, *python, "-c", DROP_COMMIT_REPLY, fault_receipt,
               example, *recovery_args, status=1)
    assert "model.commit: outcome unconfirmed" in lost.stderr, lost.stderr
    assert not recovered_output.exists() and source.read_bytes() == original_bytes

    sealed_bytes = recovered_identity.read_bytes()
    sealed = json.loads(sealed_bytes)
    assert sealed.keys() == {"documentId", "epoch", "requestId", "payloadHash"}, sealed
    committed = json.loads(fault_receipt.read_bytes())
    assert {key: committed[key] for key in sealed} == sealed, committed

    recovered = run(work, env, *python, example, *recovery_args, "--recover-latest")
    assert "Window A 1.4 m, Window B 1.2 m" in recovered.stdout, recovered.stdout
    assert recovered_output.is_file() and recovered_identity.read_bytes() == sealed_bytes
    assert source.read_bytes() == original_bytes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("prefix", nargs="?", type=Path, help="installed SketchyUp prefix")
    source.add_argument("--build", type=Path, help="install this CLI build into a temporary prefix")
    parser.add_argument("--cmake", default="cmake")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="SketchyUp installed modeling ") as directory:
        work = Path(directory)
        if args.build:
            prefix = work / "CLI installation"
            subprocess.run([args.cmake, "--install", args.build, "--prefix", prefix], check=True)
        else:
            prefix = args.prefix.resolve()
        check_installation(prefix, work)
    print("Installed modeling quickstart and lost-reply recovery passed")


if __name__ == "__main__":
    main()
