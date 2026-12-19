"""Check real graph and driving-dimension files against current and older CLI readers."""

import argparse
import hashlib
import json
from pathlib import Path
import os
import struct
import subprocess
import tempfile


def executable(value):
    path = Path(value).resolve()
    if not path.is_file() or not os.access(path, os.X_OK):
        raise argparse.ArgumentTypeError(f"expected an executable file at {path}")
    return path


def run(binary, *args):
    return subprocess.run(
        [str(binary), *(str(arg) for arg in args)],
        capture_output=True,
        text=True,
        timeout=60,
    )


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def report(result, description, status=0, stream="stdout"):
    require(
        result.returncode == status,
        f"{description} exited {result.returncode}, expected {status}. "
        f"stdout={result.stdout!r}, stderr={result.stderr!r}",
    )
    try:
        result_json = json.loads(getattr(result, stream))
    except json.JSONDecodeError as error:
        raise RuntimeError(f"{description} did not produce a JSON report") from error
    require(isinstance(result_json, dict), f"{description} did not produce a JSON object")
    return result_json


def capabilities(cli, maximum):
    result = report(run(cli, "--format-capabilities"), f"{cli} capabilities")
    require(
        result.get("documentVersion") == maximum
        and result.get("publicSchema") == f"sketchyup-document-v{maximum}"
        and result.get("containerVersion") == 2
        and result.get("readDocumentVersions") == list(range(1, maximum + 1)),
        f"{cli} did not advertise SKUPDOC v2 with schema 1 through {maximum}: {result}",
    )


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def check_graph_files(container, raw):
    data = container.read_bytes()
    require(data[:12] == b"SKUPDOC\0" + struct.pack("<I", 2), "expected SKUPDOC v2")
    size = struct.unpack_from("<I", data, 12)[0]
    manifest = json.loads(data[16 : 16 + size])
    document = manifest["chunks"][0]
    payload = data[16 + size : 16 + size + int(document["bytes"])]
    tree = json.loads(payload)
    raw_tree = json.loads(raw.read_bytes())
    graph = tree["wallGraph"]
    require(
        document["kind"] == "document"
        and document["encoding"] == "json-v36"
        and document["offset"] == "0"
        and document["sha256"] == sha256(payload)
        and manifest["requiredFeatures"].count("wall-graph-v1") == 1
        and manifest["allocatorFloors"]["nextWallNodeId"] == graph["nextNodeId"]
        and tree["version"] == raw_tree["version"] == 36
        and graph == raw_tree["wallGraph"]
        and {node["kind"] for node in graph["nodes"]} == {"point", "tee"}
        and {opening["kind"] for opening in graph["openings"]} == {"door", "window"},
        "fixture writer did not produce a checksummed v36 graph with both opening kinds",
    )
    return manifest


def probe(cli, path, version, *, raw=False, reject=False, manifest=None):
    before = path.read_bytes()
    checksum = sha256(before)
    for command in ("--validate-native", "--inspect-native"):
        label = f"{cli} {command} {path.name}"
        try:
            result = run(cli, command, path)
        finally:
            after = path.read_bytes()
            require(after == before and sha256(after) == checksum, f"{label} changed the input")
        if reject:
            failure = report(result, label, status=1, stream="stderr")
            require(
                failure.get("status") == "failed"
                and failure.get("code") == "INVALID_OPERATION"
                and bool(failure.get("error")),
                f"{label} did not report a native format rejection: {failure}",
            )
            continue
        info = report(result, label)
        require(
            info.get("valid") is True
            and info.get("documentVersion") == version
            and info.get("storage") == ("json" if raw else "container")
            and info.get("containerVersion") == (0 if raw else 2)
            and info.get("migrationNeeded") is raw
            and info.get("sha256") == checksum,
            f"{label} reported unexpected native metadata: {info}",
        )
        if manifest is not None:
            require(
                info.get("requiredFeatures") == manifest["requiredFeatures"]
                and info.get("chunks") == manifest["chunks"],
                f"{label} did not report the v36 manifest features and chunks: {info}",
            )
    result = "refused" if reject else "accepted"
    print(f"{cli}: {path.name} {result} by inspection and validation (SHA-256 {checksum})")


def main(args):
    current = args.current_cli
    capabilities(current, 37)
    for prior in args.prior_cli:
        capabilities(prior, 35)
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        writer = run(args.fixture_writer, "--write-fixtures", work)
        require(writer.returncode == 0, f"fixture writer failed: {writer.stdout}{writer.stderr}")
        container = work / "wall-graph-v36.sketchyup"
        raw = work / "wall-graph-v36.json"
        manifest = check_graph_files(container, raw)
        controls = (
            (work / "release-1.0.0-v26.sketchyup", 26, False),
            (work / "reference-geo-v35.sketchyup", 35, False),
            (work / "raw-topology-v3.json", 3, True),
        )
        readers = [current, *args.prior_cli]
        if args.graph_cli:
            capabilities(args.graph_cli, 36)
            readers.append(args.graph_cli)
            writer = run(args.rule_writer, "--write-fixtures", work)
            require(writer.returncode == 0, f"rule fixture writer failed: {writer.stderr}")
            for cli in readers:
                for suffix in ("json", "sketchyup"):
                    probe(cli, work / f"wall-rules-v37.{suffix}", 37,
                          raw=suffix == "json", reject=cli != current)
        for cli in readers:
            for path, version, is_raw in controls:
                probe(cli, path, version, raw=is_raw)
            probe(cli, container, 36, reject=cli in args.prior_cli, manifest=manifest)
            probe(cli, raw, 36, raw=True, reject=cli in args.prior_cli)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixture-writer", required=True, type=executable,
                        help="path to wall_graph_io_tests")
    parser.add_argument("--current-cli", required=True, type=executable,
                        help="path to the schema-37 sketchyup-cli")
    parser.add_argument("--prior-cli", required=True, action="append", type=executable,
                        help="path to a trusted schema-35 CLI, supplied twice")
    parser.add_argument("--graph-cli", type=executable, help="schema-36 reader without rules")
    parser.add_argument("--rule-writer", type=executable, help="path to wall_rules_io_tests")
    options = parser.parse_args()
    if bool(options.graph_cli) != bool(options.rule_writer):
        parser.error("supply --graph-cli and --rule-writer together")
    if len(options.prior_cli) != 2 or len(set(options.prior_cli)) != 2:
        parser.error("supply --prior-cli twice with two distinct schema-35 executable paths")
    main(options)
