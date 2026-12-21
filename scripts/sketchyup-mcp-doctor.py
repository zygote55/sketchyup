#!/usr/bin/env python3
"""Check the local SketchyUp inspect binding over MCP stdio."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from sketchyup_mcp_paths import add_model_arguments, check_model_arguments

PROTOCOL = "2026-07-28"
ADAPTER = "2025-11-25"
MAX_REPLY = 1024 * 1024
PROCESS_ERROR = 3
PROTOCOL_ERROR = 4
REPLY_ERROR = 5
TIMEOUT = 6


class DiagnosticError(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


def run_cli(cli, work, arguments, *, requests=b""):
    # Give the CLI private data paths and omit display, Qt overrides, and credentials.
    env = {"PATH": os.environ.get("PATH", os.defpath), "HOME": str(work),
           "LANG": "C.UTF-8", "TMPDIR": str(work)}
    for variable, directory in (("CONFIG", "config"), ("CACHE", "cache"), ("DATA", "data"),
                                ("STATE", "state"), ("RUNTIME", "runtime")):
        env[f"XDG_{variable}_DIR" if variable == "RUNTIME" else f"XDG_{variable}_HOME"] = str(
            work / directory)
    Path(env["XDG_RUNTIME_DIR"]).mkdir(mode=0o700, exist_ok=True)
    try:
        process = subprocess.run([cli, *arguments], cwd=work, env=env, input=requests,
                                 capture_output=True, timeout=15, check=False)
    except subprocess.TimeoutExpired as error:
        raise DiagnosticError(TIMEOUT, f"{arguments[0]} timed out after 15 seconds") from error
    except OSError as error:
        raise DiagnosticError(PROCESS_ERROR, f"Could not start --cli: {error.strerror}") from error
    if process.returncode:
        detail = process.stderr[:512].decode(errors="replace").strip().splitlines()
        message = f"{arguments[0]} exited {process.returncode}. Check the CLI and input model."
        if detail:
            message += " " + detail[0]
        raise DiagnosticError(PROCESS_ERROR, message)
    return process.stdout


def decode_object(raw, label):
    if len(raw) <= MAX_REPLY:
        try:
            value = json.loads(raw)
        except (ValueError, RecursionError):
            value = None
        if isinstance(value, dict):
            return value
    raise DiagnosticError(REPLY_ERROR, f"{label} did not return a bounded JSON object")


def rpc_result(raw, request_id, method, protocol, adapter):
    reply = decode_object(raw, method)
    if (reply.get("jsonrpc") != "2.0" or type(reply.get("id")) is not int
            or reply["id"] != request_id):
        raise DiagnosticError(REPLY_ERROR, f"{method} returned an invalid JSON-RPC envelope")
    error = reply.get("error")
    if isinstance(error, dict):
        code = error.get("code")
        if method in ("server/discover", "initialize"):
            data = error.get("data")
            supported = data.get("supported") if isinstance(data, dict) else None
            versions = f" Server advertises {supported}." if isinstance(supported, list) else ""
            raise DiagnosticError(
                PROTOCOL_ERROR, f"{method} rejected MCP {protocol} (JSON-RPC {code})."
                f"{versions} Use a client and CLI with the same MCP protocol.")
        raise DiagnosticError(REPLY_ERROR, f"{method} failed (JSON-RPC {code})")
    result = reply.get("result")
    if not isinstance(result, dict) or (not adapter and result.get("resultType") != "complete"):
        raise DiagnosticError(REPLY_ERROR, f"{method} did not return a complete result")
    return result


def tool_result(result, name):
    value = result.get("structuredContent")
    if result.get("isError") is not False or not isinstance(value, dict):
        code = value.get("code") if isinstance(value, dict) else None
        raise DiagnosticError(REPLY_ERROR, f"{name} did not return a model result (code {code})")
    return value


def check_mcp(cli, model, work, protocol, adapter):
    query = "entities.query"
    metadata = {"io.modelcontextprotocol/protocolVersion": protocol,
                "io.modelcontextprotocol/clientCapabilities": {}}
    calls = [
        ("server/discover", {}),
        ("tools/list", {}),
        ("tools/call", {"name": "model.summary", "arguments": {}}),
        ("tools/call", {"name": "model.inspect", "arguments": {
            "query": query, "arguments": {"limit": 1}}}),
    ]
    arguments = ["--mcp", "--profile", "inspect", "--input", model]
    if adapter:
        arguments += ["--mcp-adapter", protocol]
        calls[0] = ("initialize", {"protocolVersion": protocol, "capabilities": {},
                                   "clientInfo": {"name": "sketchyup-doctor", "version": "1"}})
    requests = []
    for index, (method, params) in enumerate(calls, 1):
        requests.append({"jsonrpc": "2.0", "id": index, "method": method,
                         "params": params if adapter else {"_meta": metadata, **params}})
        if method == "initialize":
            requests.append({"jsonrpc": "2.0", "method": "notifications/initialized"})
    wire = "".join(json.dumps(request) + "\n" for request in requests)
    output = run_cli(cli, work, arguments, requests=wire.encode())
    replies = output.splitlines()
    if len(replies) != len(calls):
        raise DiagnosticError(REPLY_ERROR, "Expected four newline-delimited MCP replies")
    discovery, listing, summary_result, inspection_result = (
        rpc_result(reply, index, method, protocol, adapter)
        for index, (reply, (method, _)) in enumerate(zip(replies, calls), 1))
    versions = discovery.get("supportedVersions")
    if adapter:
        capabilities = discovery.get("capabilities")
        if (discovery.get("protocolVersion") != protocol or not isinstance(capabilities, dict)
                or not isinstance(capabilities.get("tools"), dict)):
            raise DiagnosticError(PROTOCOL_ERROR, f"Expected MCP {protocol} with tools")
    elif not isinstance(versions, list) or protocol not in versions:
        raise DiagnosticError(PROTOCOL_ERROR, f"Discovery did not advertise MCP {protocol}")
    tools = listing.get("tools")
    if (not isinstance(tools, list) or "nextCursor" in listing
            or not all(any(isinstance(tool, dict) and tool.get("name") == name
                           and isinstance(tool.get("annotations"), dict)
                           and tool["annotations"].get("readOnlyHint") is True for tool in tools)
                       for name in ("model.summary", "model.inspect"))):
        raise DiagnosticError(REPLY_ERROR, "Read-only compact model tools missing from tools/list")
    summary = tool_result(summary_result, "model.summary")
    inspect_grants = {"inspect": True, "automate": False, "image": False,
                      "save": False, "export": False}
    document = summary.get("documentId")
    revision = summary.get("revision")
    if (summary.get("profile") != "inspect" or summary.get("grants") != inspect_grants
            or not isinstance(document, str) or not document or not isinstance(revision, str)
            or re.fullmatch(r"0|[1-9][0-9]*", revision) is None):
        raise DiagnosticError(REPLY_ERROR, "Model summary did not confirm the inspect binding")
    result = tool_result(inspection_result, "model.inspect")
    data = result.get("data")
    if (result.get("documentId") != document or result.get("revision") != revision
            or result.get("query") != query or not isinstance(data, dict)
            or not isinstance(data.get("items"), list) or len(data["items"]) > 1):
        raise DiagnosticError(REPLY_ERROR, "Inspection did not return the bounded model query")
    return {"protocolVersion": protocol, "profile": "inspect", "toolsListed": len(tools),
            "inspectionQuery": query}


def check_helpers(cli, work):
    result = decode_object(run_cli(cli, work, ["--optional-capabilities"]),
                           "--optional-capabilities")
    if result.get("apiVersion") != 1 or result.get("sideEffects") != "none":
        raise DiagnosticError(REPLY_ERROR, "Unrecognized optional-capabilities report")
    helpers = {}
    for name in ("blender", "textGeometry", "extensions"):
        helper = result.get(name)
        if not isinstance(helper, dict) or type(helper.get("executablePresent")) is not bool:
            raise DiagnosticError(REPLY_ERROR, f"Missing executable presence for {name}")
        helpers[name] = "present (untested)" if helper["executablePresent"] else "unavailable"
    return helpers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_model_arguments(parser)
    wire = parser.add_mutually_exclusive_group()
    wire.add_argument("--mcp-adapter", choices=[ADAPTER], help="Check the initialize handshake")
    wire.add_argument("--protocol-version", default=PROTOCOL,
                      help=f"MCP wire version to request (default {PROTOCOL})")
    args = parser.parse_args()
    check_model_arguments(parser, args)
    if re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}", args.protocol_version) is None:
        parser.error("--protocol-version must use YYYY-MM-DD")
    try:
        with tempfile.TemporaryDirectory(prefix="sketchyup-mcp-doctor-") as directory:
            work = Path(directory)
            report = check_mcp(args.cli, args.input, work, args.mcp_adapter or args.protocol_version,
                               adapter=bool(args.mcp_adapter))
            report["optionalHelpers"] = check_helpers(args.cli, work)
    except DiagnosticError as error:
        print(f"MCP check failed: {error}", file=sys.stderr)
        return error.status
    except OSError as error:
        print(f"MCP check could not set up temporary paths: {error}", file=sys.stderr)
        return PROCESS_ERROR
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
