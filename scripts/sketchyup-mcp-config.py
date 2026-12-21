#!/usr/bin/env python3
"""Print a stdio MCP server configuration for an explicitly bound model."""

import argparse
import json
import os
import sys
from pathlib import Path

sys.dont_write_bytecode = True
from sketchyup_mcp_paths import absolute_path, add_model_arguments, check_model_arguments


def check_destination(parser, path: Path, option: str, *, directory=False):
    if path.exists():
        if directory and path.is_dir() and os.access(path, os.W_OK | os.X_OK):
            return
        if (not directory and path.is_file() and os.access(path, os.W_OK)
                and os.access(path.parent, os.W_OK | os.X_OK)):
            return
        parser.error(f"{option} must name a writable {'directory' if directory else 'file'}")
    parent = path.parent
    if directory:
        parent = next((ancestor for ancestor in path.parents if ancestor.exists()), parent)
    if path.is_symlink() or not parent.is_dir() or not os.access(parent, os.W_OK | os.X_OK):
        parser.error(f"{option} requires an accessible, writable parent directory")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", required=True, choices=("claude-code", "codex", "cursor"))
    add_model_arguments(parser)
    parser.add_argument("--profile", choices=("inspect", "automate"), default="inspect")
    parser.add_argument("--outcomes", type=absolute_path, help="explicit private outcome directory")
    parser.add_argument("--output", type=absolute_path, help="explicit R130 save destination")
    args = parser.parse_args()
    check_model_arguments(parser, args)

    command = str(args.cli)
    argv = ["--mcp", "--profile", args.profile, "--input", str(args.input)]
    if args.profile == "inspect":
        if args.outcomes is not None or args.output is not None:
            parser.error("--outcomes and --output require --profile automate")
    else:
        if args.outcomes is None:
            parser.error("--profile automate requires --outcomes")
        check_destination(parser, args.outcomes, "--outcomes", directory=True)
        if args.output is not None:
            check_destination(parser, args.output, "--output")
        outcome_root = args.outcomes.resolve()
        for option, path in (("--input", args.input), ("--output", args.output)):
            if path is not None and path.resolve().is_relative_to(outcome_root):
                parser.error(f"{option} must be outside the private outcome directory")
        argv.extend(["--outcomes", str(args.outcomes)])
        if args.output is not None:
            argv.extend(["--output", str(args.output)])

    if args.client == "cursor":
        argv.extend(["--mcp-adapter", "2025-11-25"])
    if args.client == "codex":
        # JSON and TOML basic strings share the escapes emitted here.
        def toml_string(value):
            return json.dumps(value, ensure_ascii=False).replace("\x7f", "\\u007f")

        print("[mcp_servers.sketchyup]")
        print(f"command = {toml_string(command)}")
        print("args = [" + ", ".join(map(toml_string, argv)) + "]")
    else:
        if any("${" in value for value in (command, *argv)):
            parser.error("Use paths without ${...} client variable expansion syntax")
        server = {"command": command, "args": argv}
        if args.client == "claude-code":
            server["type"] = "stdio"
        print(json.dumps({"mcpServers": {"sketchyup": server}}, indent=2))


if __name__ == "__main__":
    main()
