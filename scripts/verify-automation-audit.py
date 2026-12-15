#!/usr/bin/env python3
"""Reproduce the offline headless automation audit and verify a saved window edit."""
import argparse
import base64
from contextlib import contextmanager, suppress
import hashlib
import json
import math
import os
from pathlib import Path
import selectors
import shutil
import subprocess
import sys
import tempfile
import time


TIMEOUT = 60
PROTOCOL = "2026-07-28"
SWATCH = "Audit unused swatch"
MCP_META = {
    "io.modelcontextprotocol/clientCapabilities": {},
    "io.modelcontextprotocol/protocolVersion": PROTOCOL,
}
# Preserve the request byte for byte for comparisons with future discovery protocols.
TOOLS_LIST = (
    b'{"jsonrpc":"2.0","id":3,"method":"tools/list","params":{"_meta":'
    b'{"io.modelcontextprotocol/protocolVersion":"2026-07-28",'
    b'"io.modelcontextprotocol/clientCapabilities":{}}}}\n'
)
DISCOVERY_BASELINE = {
    "cliVersion": "1.9.0", "responseBytes": 242040, "tools": 67,
    "fallbackDescriptions": 56, "outputSchemas": 0,
}


def wire(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode() + b"\n"


def rpc(request_id, method, **params):
    return dict(jsonrpc="2.0", id=request_id, method=method, params={"_meta": MCP_META, **params})


@contextmanager
def stdio(command, **settings):
    """Exchange one request at a time and retain the actual LF-terminated reply size."""
    with tempfile.TemporaryFile() as stderr, selectors.DefaultSelector() as selector:
        process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=stderr, **settings)
        selector.register(process.stdout, selectors.EVENT_READ)
        rejected = False

        def exchange(request):
            nonlocal rejected
            process.stdin.write(request)
            process.stdin.flush()
            deadline = time.monotonic() + TIMEOUT
            response = bytearray()
            while not response.endswith(b"\n"):
                if not selector.select(max(0, deadline - time.monotonic())):
                    raise TimeoutError(f"{command[1]} did not reply within {TIMEOUT}s")
                chunk = os.read(process.stdout.fileno(), 65536)
                assert chunk, (command[1], "EOF before a complete reply")
                response.extend(chunk)
                assert len(response) <= 4 * 1024 * 1024, "Unexpectedly large stdio line"
                if not response.endswith(b"\n") and time.monotonic() >= deadline:
                    raise TimeoutError(f"{command[1]} did not finish replying within {TIMEOUT}s")
            assert response.count(b"\n") == 1, "Expected one JSON line per request"
            result = json.loads(response)
            rejected |= result.get("ok") is False
            sizes = {"requestBytes": len(request), "responseBytes": len(response)}
            if request == TOOLS_LIST:
                sizes["responseSha256"] = hashlib.sha256(response).hexdigest()
            return result, sizes

        try:
            yield exchange
            extra, _ = process.communicate(timeout=TIMEOUT)
            # --session reports a nonzero exit after any rejected envelope, even
            # when subsequent requests succeed and the stream closes cleanly.
            codes = (0, 1) if rejected and command[1] == "--session" else (0,)
            assert process.returncode in codes and not extra, (
                command[1], process.returncode, extra[:500],
            )
        except Exception:
            stderr.seek(0)
            diagnostic = stderr.read(2000).decode(errors="replace").strip()
            if diagnostic:
                print(f"{command[1]} stderr: {diagnostic}", file=sys.stderr)
            raise
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=TIMEOUT)
            for pipe in (process.stdin, process.stdout):
                with suppress(OSError):
                    pipe.close()


class Transport:
    def __init__(self, exchange, mode):
        self.exchange = exchange
        self.mode = mode
        self.request_id = 0

    def mcp(self, request):
        result, sizes = self.exchange(request)
        assert result["jsonrpc"] == "2.0" and result["id"] == json.loads(request)["id"], result
        return result, sizes

    def call(self, **request):
        self.request_id += 1
        request = dict(apiVersion=1, **request)
        if self.mode == "session":
            request_id = str(self.request_id)
            result, sizes = self.exchange(wire(dict(id=request_id, request=request)))
            assert result["id"] == request_id and isinstance(result["ok"], bool), result
            return result, sizes
        tool = request.get("operation", request.get("query"))
        result, sizes = self.mcp(wire(rpc(self.request_id, "tools/call", name=tool,
                                          arguments=request)))
        # All tools/call envelopes are valid. Negative probes must reach the backend.
        assert "error" not in result, result
        payload = result["result"]
        assert isinstance(payload["isError"], bool), payload
        key = "error" if payload["isError"] else "result"
        return {"ok": not payload["isError"], key: payload["structuredContent"]}, sizes


def success(reply):
    result, _ = reply
    assert result["ok"], result
    return result["result"]


def observation(reply):
    result, sizes = reply
    if result["ok"]:
        return dict(ok=True, **sizes)
    error = result["error"]
    error_fields = {key: error[key] for key in ("code", "message", "details") if key in error}
    return dict(ok=False, **error_fields, **sizes)


def discovery(client, version):
    catalog, sizes = client.mcp(TOOLS_LIST)
    legacy = dict(jsonrpc="2.0", id=1, method="initialize", params=dict(
        protocolVersion="2025-11-25", capabilities={},
        clientInfo=dict(name="r120-probe", version="1")))
    refused, legacy_sizes = client.mcp(wire(legacy))
    assert refused["error"]["code"] == -32602, refused
    discovered, discover_sizes = client.mcp(wire(rpc(4, "server/discover")))
    result = discovered["result"]
    assert PROTOCOL in result["supportedVersions"], result
    assert result["_meta"]["io.modelcontextprotocol/serverInfo"] == {
        "name": "sketchyup", "version": version,
    }, result
    listing = catalog["result"]
    assert listing["resultType"] == "complete" and "nextCursor" not in listing
    assert listing["ttlMs"] == 0 and listing["cacheScope"] == "private"
    tools = listing["tools"]
    names = {tool["name"] for tool in tools}
    assert len(names) == len(tools) and {
        "session.describe", "entities.query", "measure.entity", "transaction.apply",
        "transaction.commit", "document.save",
    } <= names
    assert all(isinstance(tool["inputSchema"], dict) for tool in tools)
    observed = dict(
        cliVersion=version, responseBytes=sizes["responseBytes"], tools=len(tools),
        fallbackDescriptions=sum(
            tool.get("description") == tool["name"] + ": shared versioned SketchyUp operation"
            for tool in tools
        ),
        outputSchemas=sum("outputSchema" in tool for tool in tools),
    )
    # A supported modern envelope still may not use the legacy method.
    modern_initialize, modern_sizes = client.mcp(wire(rpc(2, "initialize")))
    assert modern_initialize["error"]["code"] == -32601, modern_initialize
    unsupported = {**MCP_META, "io.modelcontextprotocol/protocolVersion": "2025-11-25"}
    negative = {}
    for label, request, code in (
        ("unsupportedVersion", rpc(5, "server/discover", _meta=unsupported), -32022),
        ("missingMetadata", dict(jsonrpc="2.0", id=6, method="tools/list", params={}), -32602),
        ("catalogCursor", rpc(7, "tools/list", cursor="next"), -32602),
    ):
        reply, lengths = client.mcp(wire(request))
        assert reply["error"]["code"] == code, reply
        negative[label] = dict(error=reply["error"], **lengths)
    client.request_id = 7
    return dict(
        protocolVersion=PROTOCOL, toolsListRequest=TOOLS_LIST.decode(),
        toolsListRequestBytes=sizes["requestBytes"], baseline=DISCOVERY_BASELINE, observed=observed,
        responseSha256=sizes["responseSha256"], matchesBaseline=observed == DISCOVERY_BASELINE,
        handshake=dict(
            legacyInitialize=dict(error=refused["error"], **legacy_sizes),
            initializeWithMetadata=dict(error=modern_initialize["error"], **modern_sizes),
            serverDiscover=dict(supportedVersions=result["supportedVersions"], **discover_sizes),
            **negative,
        ),
    )


def terrain_filter(client):
    info = success(client.call(operation="session.describe"))
    query = dict(query="entities.query", documentId=info["documentId"],
                 expectedRevision=info["revision"], recursive=True)
    unfiltered = success(client.call(**query))["data"]
    terrains = [item for item in unfiltered["items"] if item["ownerKind"] == "terrain"]
    assert len(terrains) == 1, unfiltered
    reply = client.call(**query, kind="terrain")
    record = observation(reply)
    if record["ok"]:
        assert success(reply)["data"]["items"] == terrains
    else:
        assert record.get("code") == "INVALID_REQUEST", record
    return dict(request=dict(query="entities.query", recursive=True, kind="terrain"),
                unfilteredTerrainNames=[item["name"] for item in terrains], filtered=record)


def windows(client, info):
    result = success(client.call(query="entities.query", documentId=info["documentId"],
                                 expectedRevision=info["revision"], recursive=True))["data"]
    # The recipe's slot order is stable by body ID. Labels can change independently.
    items = sorted(
        (item for item in result["items"] if item["ownerKind"] == "component"),
        key=lambda item: int(item["ref"]["body"]),
    )
    assert len(items) == 2, items
    return items


def label_counts(client, info, entries):
    counts = {}
    for label in ("Window A", "Window B", "Recipe window"):
        result = success(client.call(query="entities.query", documentId=info["documentId"],
                                     expectedRevision=info["revision"], recursive=True,
                                     nameContains=label))["data"]
        expected = [item for item in entries if label in item["name"]]
        assert result["total"] == len(expected) and result["items"] == expected, result
        counts[label] = len(expected)
    return counts


def measure_request(info, target):
    return dict(documentId=info["documentId"], expectedRevision=info["revision"],
                query="measure.entity", target=target, space="world")


def measure(client, info, target):
    return success(client.call(**measure_request(info, target)))["data"]


def dimensions(measurement):
    return measurement["bounds"]["dimensions"]


def near(actual, expected):
    assert len(actual) == len(expected) and all(
        math.isclose(a, b, rel_tol=0, abs_tol=1e-6) for a, b in zip(actual, expected)
    ), (actual, expected)


def resize_room(client, probes):
    info = success(client.call(operation="session.describe"))
    entries = windows(client, info)
    labels = label_counts(client, info, entries)
    first, sibling = (item["ref"] for item in entries)
    assert entries[0]["definition"] == entries[1]["definition"], entries
    before = measure(client, info, first)
    sibling_before = measure(client, info, sibling)
    near(dimensions(before), [1.2, .1, 1])
    resize = dict(command="assembly.window.resize", body=first["body"], scope="instance", width=1.4)

    def op(operation, **fields):
        return client.call(operation=operation, documentId=info["documentId"], **fields)

    def begin():
        draft = success(op("transaction.begin", expectedRevision=info["revision"]))
        assert draft["stageVersion"] == draft["commandCount"] == 0, draft
        return draft["transactionId"]

    def apply(transaction, name, command):
        return op("transaction.apply", transactionId=transaction, operationId=name,
                  expectedVersion=0, commands=[command])

    preflights = {}
    for name, command in probes.items():
        transaction = begin()
        record = observation(apply(transaction, name, command))
        assert not record["ok"] and record["code"] in ("INVALID_OPERATION", "INVALID_REQUEST"), record
        draft = success(op("transaction.describe", transactionId=transaction))
        assert draft["stageVersion"] == draft["commandCount"] == 0, draft
        preflights[name] = record
        assert success(op("transaction.abort", transactionId=transaction))["status"] == "aborted"
    assert success(client.call(operation="session.describe"))["revision"] == info["revision"]

    transaction = begin()
    invalid = {}
    mutations = {
        "width1400Metres": dict(width=1400),
        "definitionScope": dict(scope="definition"),
        "numericBody": dict(body=int(first["body"])),
        "unknownCommand": dict(command="assembly.window.unknown"),
        "extraField": dict(extra=True),
    }
    for name, fields in mutations.items():
        command = {**resize, **fields}
        result = observation(apply(transaction, name, command))
        assert not result["ok"] and result["code"] == "INVALID_REQUEST" and result["message"], (
            name, result)
        invalid[name] = dict(command=command, response=result)
    draft = success(op("transaction.describe", transactionId=transaction))
    assert draft["stageVersion"] == draft["commandCount"] == 0, draft

    def stage(transaction):
        applied = success(apply(transaction, "resize", resize))
        assert applied["stageVersion"] == applied["commandCount"] == 1, applied
        proposed = dict(info, revision=applied["proposedRevision"])
        preview = success(op("transaction.inspect", transactionId=transaction,
                             request=dict(apiVersion=1, **measure_request(proposed, first))))
        near(dimensions(preview["data"]), [1.4, .1, 1])
        assert measure(client, info, first) == before
        return applied["stageVersion"]

    stage(transaction)
    assert success(op("transaction.abort", transactionId=transaction))["status"] == "aborted"
    assert measure(client, info, first) == before
    assert measure(client, info, sibling) == sibling_before

    transaction = begin()
    version = stage(transaction)
    sealed = success(op("transaction.preview", transactionId=transaction, expectedVersion=version))
    keys = {key: sealed[key] for key in ("requestId", "payloadHash")}
    receipt = success(op("transaction.commit", **keys))
    assert receipt["status"] == "committed", receipt
    revision = receipt["result"]["revision"]
    assert int(revision) == int(info["revision"]) + 1, receipt
    assert success(op("transaction.commit", **keys)) == receipt
    assert success(client.call(operation="session.describe"))["revision"] == revision
    stale = observation(op("transaction.begin", expectedRevision=info["revision"]))
    assert not stale["ok"] and stale["code"] == "STALE_REVISION", stale
    committed = dict(info, revision=revision)
    after = measure(client, committed, first)
    near(dimensions(after), [1.4, .1, 1])
    assert measure(client, committed, sibling) == sibling_before
    edited, untouched = windows(client, committed)
    assert untouched == entries[1]
    assert edited["definition"] != untouched["definition"]
    assert success(op("document.save", expectedRevision=revision))["status"] == "saved"
    return dict(
        roomNames=[item["name"] for item in entries], labelCounts=labels,
        preflights=preflights, invalidResize=invalid,
        checks=dict(abortPreservedLiveModel=True, invalidInputsPreservedDraft=True,
                    committedRevisionDelta=1, duplicateCommitSameReceipt=True,
                    staleRevisionCode=stale["code"], resizeCommand=resize,
                    beforeDimensionsMetres=[round(value, 6) for value in dimensions(before)],
                    afterDimensionsMetres=[round(value, 6) for value in dimensions(after)],
                    siblingDimensionsMetres=[round(value, 6) for value in dimensions(sibling_before)],
                    siblingPreserved=True),
    ), (first, sibling), (dimensions(after), dimensions(sibling_before)), (keys, receipt)


def isolated_settings(directory):
    # Keep application data, caches and any temporary Qt paths away from the user's session.
    env = os.environ.copy()
    env.update(LANG="C.UTF-8", LC_ALL="C.UTF-8")
    for name in list(env):
        if name.upper().startswith(("OPENAI_", "OLLAMA_", "SKETCHYUP_")) or name.upper().endswith("_PROXY"):
            del env[name]
    for name in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM", "DBUS_SESSION_BUS_ADDRESS"):
        env.pop(name, None)
    for name in ("HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME",
                 "XDG_STATE_HOME", "XDG_RUNTIME_DIR", "TMPDIR"):
        path = directory / name.lower()
        path.mkdir(mode=0o700)
        env[name] = str(path)
    return dict(cwd=directory, env=env)


def audit(cli, root, directory):
    settings = isolated_settings(directory)

    def run(*arguments):
        proc = subprocess.run([cli, *arguments], capture_output=True, timeout=TIMEOUT, **settings)
        assert proc.returncode == 0, (arguments, proc.stdout[-1500:], proc.stderr[-1500:])
        return proc.stdout

    def script(name, command, source, *arguments):
        request = wire([command])
        Path(directory, name + ".json").write_bytes(request)
        response = run("--input", source, "--script", name + ".json", *arguments)
        return json.loads(response), dict(command=command, requestBytes=len(request),
                                          responseBytes=len(response))

    version = run("--version").decode().strip().split()[-1]
    recipe = root / "examples/room-recipe-v1.json"
    source_dem = root / "tests/fixtures/terrain-dem-v34.sketchyup"
    original_fixtures = {path: path.read_bytes() for path in (recipe, source_dem)}
    shutil.copyfile(source_dem, directory / "terrain.sketchyup")
    rows = run("--recipe", recipe, "--new", "--output", "shipped.sketchyup",
               "--outcomes", "recipe-outcomes").splitlines()
    assert rows and all(json.loads(row)["ok"] for row in rows), rows[-1:]
    source = "room.sketchyup"
    swatch, _ = script("create-swatch",
                       dict(command="material.create", name=SWATCH, color=[.3, .4, .5]),
                       "shipped.sketchyup", "--output", source)
    original_room = (directory / source).read_bytes()
    probes = {
        "terrainSource": dict(
            command="terrain.inspect_source", format="points", columns="XYZ", units="m",
            data=base64.b64encode(b"0 0 10\n2 0 11\n0 3 12\n2 3 13\n").decode(),
        ),
        "purgeDryRun": dict(command="document.purge_unused", dryRun=True),
    }
    inspection, terrain_script = script("inspect-terrain", probes["terrainSource"], source)
    assert inspection["status"] == "inspected", inspection
    terrain = inspection["inspection"]
    assert terrain["sourceExtents"] == {
        "min": [0, 0, 10], "max": [2, 3, 13], "units": "m",
    }, terrain
    terrain_script.update(status=inspection["status"], sourceExtents=terrain["sourceExtents"],
                          proposedOrigin=terrain["proposedOrigin"])
    purge, purge_script = script("purge-preview", probes["purgeDryRun"], source)
    report, = purge["purgeOperations"]
    removed_names = [item["name"] for item in report["materials"]["removed"]]
    assert report["dryRun"] and SWATCH in removed_names, report
    assert purge["revision"] == inspection["revision"] == swatch["revision"]
    purge_script.update(status=purge["status"], dryRun=report["dryRun"],
                        candidateMaterials=sorted(removed_names))

    report = dict(cliVersion=version,
                  script=dict(terrainSource=terrain_script, purgeDryRun=purge_script))
    for mode in ("session", "mcp"):
        saved = mode + "-copy.sketchyup"
        outcomes = mode + "-outcomes"
        with stdio([cli, "--" + mode, "--input", source, "--output", saved,
                    "--outcomes", outcomes], **settings) as exchange:
            client = Transport(exchange, mode)
            if mode == "mcp":
                report["mcpDiscovery"] = discovery(client, version)
            observed, refs, expected, (keys, receipt) = resize_room(client, probes)
        run("--validate-native", saved)
        saved_bytes = (directory / saved).read_bytes()
        assert saved_bytes != original_room
        with stdio([cli, "--" + mode, "--input", saved, "--outcomes", outcomes],
                   **settings) as exchange:
            client = Transport(exchange, mode)
            reopened = success(client.call(operation="session.describe"))
            assert label_counts(client, reopened, windows(client, reopened)) == observed["labelCounts"]
            replay = success(client.call(operation="transaction.commit",
                                         documentId=reopened["documentId"], **keys))
            assert replay == receipt and reopened["revision"] == receipt["result"]["revision"]
            for ref, measured in zip(refs, expected):
                target = dict(ref, documentId=reopened["documentId"])
                near(dimensions(measure(client, reopened, target)), measured)
        assert (directory / saved).read_bytes() == saved_bytes
        with stdio([cli, "--" + mode, "--input", "terrain.sketchyup",
                    "--outcomes", mode + "-terrain-outcomes"], **settings) as exchange:
            observed["terrainFilter"] = terrain_filter(Transport(exchange, mode))
        observed["checks"]["separateCopyValidatedAndReopened"] = True
        observed["checks"]["reopenedCommitSameReceipt"] = True
        report[mode] = observed
    assert (directory / source).read_bytes() == original_room
    assert (directory / "terrain.sketchyup").read_bytes() == original_fixtures[source_dem]
    assert all(path.read_bytes() == content for path, content in original_fixtures.items())
    report["sourceFilesPreserved"] = True
    return report


def main():
    if not __debug__:
        raise SystemExit("Run the audit with Python assertions enabled")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="sketchyup-automation-audit-") as directory:
        print(json.dumps(audit(args.cli.resolve(), args.root.resolve(), Path(directory)),
                         sort_keys=True, indent=2))


if __name__ == "__main__":
    main()
