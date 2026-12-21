#!/usr/bin/env python3
"""Exercise the offline setup tools in a temporary install layout."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def run(script, env, *argv, status=0):
    result = subprocess.run([sys.executable, "-B", script, *argv], env=env,
                            capture_output=True, text=True, timeout=40)
    assert result.returncode == status, (result.args, result.returncode, result.stdout, result.stderr)
    if status:
        assert not result.stdout, result.stdout
        return result.stderr
    assert not result.stderr, result.stderr
    return result.stdout


def check_doctor(doctor, env, cli, model, prefix, root):
    argv = ("--cli", cli, "--input", model)
    before = model.read_bytes()
    report = json.loads(run(doctor, env, *argv))
    assert report == {
        "protocolVersion": "2026-07-28", "profile": "inspect",
        "toolsListed": 5, "inspectionQuery": "entities.query",
        "optionalHelpers": dict.fromkeys(("blender", "textGeometry", "extensions"), "unavailable"),
    }, report

    adapted = json.loads(run(doctor, env, *argv, "--mcp-adapter", "2025-11-25"))
    assert adapted == {**report, "protocolVersion": "2025-11-25"}, adapted
    error = run(doctor, env, *argv, "--protocol-version", "2025-11-25", status=4)
    assert "-32022" in error and "2026-07-28" in error, error
    assert "--cli" in run(doctor, env, "--cli", root / "missing", "--input", model, status=2)
    assert "--input" in run(doctor, env, "--cli", cli, "--input", root / "missing", status=2)
    invalid = root / "corrupt.sketchyup"
    invalid.write_text("not a model")
    error = run(doctor, env, "--cli", cli, "--input", invalid, status=3)
    assert "input model" in error, error

    marker = root / "helper-executed"
    for helper in (root / "path/blender", prefix / "lib/sketchyup/sketchyup-extension-worker",
                   cli.with_name("sketchyup-text-worker")):
        helper.write_text(f'#!/bin/sh\nprintf executed > "{marker}"\nexit 1\n')
        helper.chmod(0o700)
    report = json.loads(run(doctor, env, *argv))
    assert set(report["optionalHelpers"].values()) == {"present (untested)"}, report
    assert not marker.exists() and model.read_bytes() == before

    fake = root / "fake-cli"
    fake.write_text("#!/bin/sh\nprintf '%s\\n' invalid invalid invalid invalid\n")
    fake.chmod(0o700)
    error = run(doctor, env, "--cli", fake, "--input", model, status=5)
    assert "server/discover" in error and "JSON" in error, error


def check_config(config, env, cli, model, root):
    argv = ("--cli", cli, "--input", model)
    inspect = ["--mcp", "--profile", "inspect", "--input", str(model)]
    for client in ("claude-code", "cursor"):
        report = json.loads(run(config, env, "--client", client, *argv))
        server = {"command": str(cli), "args": inspect}
        if client == "claude-code":
            server["type"] = "stdio"
        else:
            server["args"] = inspect + ["--mcp-adapter", "2025-11-25"]
        assert report == {"mcpServers": {"sketchyup": server}}, report
    snippet = run(config, env, "--client", "codex", *argv)
    section, command, args = snippet.splitlines()
    assert section == "[mcp_servers.sketchyup]", snippet
    assert json.loads(command.removeprefix("command = ")) == str(cli), snippet
    assert json.loads(args.removeprefix("args = ")) == inspect, snippet

    outcomes = root / "private outcomes"
    output = root / "result model.sketchyup"
    claude = ("--client", "claude-code", *argv)
    automate = (*claude, "--profile", "automate", "--outcomes", outcomes)
    report = json.loads(run(config, env, *automate))
    expected = ["--mcp", "--profile", "automate", "--input", str(model),
                "--outcomes", str(outcomes)]
    assert report["mcpServers"]["sketchyup"]["args"] == expected, report
    report = json.loads(run(config, env, *automate, "--output", output))
    assert report["mcpServers"]["sketchyup"]["args"] == expected + ["--output", str(output)], report
    cursor = run(config, env, "--client", "cursor", *argv, "--profile", "automate",
                 "--outcomes", outcomes, "--output", output)
    assert json.loads(cursor)["mcpServers"]["sketchyup"]["args"] == expected + [
        "--output", str(output), "--mcp-adapter", "2025-11-25"]
    assert not outcomes.exists() and not output.exists()

    outcomes.mkdir()
    outcome_model = outcomes / "model.sketchyup"
    for invalid_args, option in (
        (("--profile", "automate"), "--outcomes"),
        (("--outcomes", outcomes), "--profile automate"),
        (("--output", output), "--profile automate"),
        (("--profile", "automate", "--outcomes", model), "--outcomes"),
        (("--profile", "automate", "--outcomes", root), "outside"),
        (("--profile", "automate", "--outcomes", outcomes, "--output", outcome_model),
         "outside"),
        (("--profile", "automate", "--outcomes", outcomes, "--output", root / "missing" / "output"),
         "--output"),
        (("--outcomes", "relative"), "absolute"),
    ):
        error = run(config, env, *claude, *invalid_args, status=2)
        assert option in error, error


def main():
    cli = Path(sys.argv[1]).resolve()
    fixture = Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="sketchyup-mcp-test-") as directory:
        root = Path(directory)
        prefix = root / 'package with spaces "and quotes"'
        tools = prefix / "lib/sketchyup"
        tools.mkdir(parents=True)
        installed_cli = prefix / "bin/sketchyup-cli"
        installed_cli.parent.mkdir()
        shutil.copy2(cli, installed_cli)
        model = root / "sample model 🚪.sketchyup"
        shutil.copy2(fixture, model)
        for script in ("sketchyup-mcp-doctor.py", "sketchyup-mcp-config.py", "sketchyup_mcp_paths.py"):
            shutil.copy2(ROOT / "scripts" / script, tools / script)
        (root / "path").mkdir()
        env = dict(os.environ, PATH=str(root / "path"),
                   DISPLAY=":unavailable", WAYLAND_DISPLAY="unavailable",
                   QT_QPA_PLATFORM="unavailable")
        for option, first, second in (
            ("--profile", "inspect", "automate"), ("--input", model, model),
            ("--outcomes", root / "old", root / "new"), ("--output", root / "one", root / "two")
        ):
            common = [installed_cli, "--mcp"]
            for flag, value in (("--profile", "automate"), ("--input", model),
                                ("--outcomes", root / "store")):
                if option != flag:
                    common.extend([flag, value])
            refused = subprocess.run([*common, option, first, option, second], input="",
                                     env=env, capture_output=True, text=True, timeout=10)
            assert refused.returncode != 0 and not refused.stdout, refused
            assert "only once" in refused.stderr, refused
        assert not (root / "store").exists()
        check_doctor(tools / "sketchyup-mcp-doctor.py", env, installed_cli, model, prefix, root)
        check_config(tools / "sketchyup-mcp-config.py", env, installed_cli, model, root)
    print("Offline MCP discovery, inspection, helper presence and config generation passed")


if __name__ == "__main__":
    main()
