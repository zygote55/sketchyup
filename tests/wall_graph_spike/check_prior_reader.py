"""Probe a schema-35 CLI with retained fixtures and synthetic refusals."""

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def run_cli(cli, *args):
    return subprocess.run([str(cli), *args], capture_output=True, text=True, timeout=30)


def with_unknown_feature(original, change_v26_layout=False):
    header = b"SKUPDOC\0" + struct.pack("<I", 2)
    if not original.startswith(header):
        raise RuntimeError("Expected a retained SKUPDOC v2 container")
    size = struct.unpack_from("<I", original, 12)[0]
    manifest = json.loads(original[16 : 16 + size])
    manifest["requiredFeatures"].append("wall-graph-v1")
    if change_v26_layout:
        manifest["allocatorFloors"]["nextWallNodeId"] = "1"
        manifest["chunks"][0]["encoding"] = "json-v36"
    encoded = json.dumps(manifest, separators=(",", ":")).encode()
    return header + struct.pack("<I", len(encoded)) + encoded + original[16 + size :]


def probe(cli, path, contents, *, version=None, migration_needed=False, error=None):
    path.write_bytes(contents)
    for command in ("--validate-native", "--inspect-native"):
        try:
            result = run_cli(cli, command, str(path))
        finally:
            if path.read_bytes() != contents:
                raise RuntimeError(f"{command} changed {path.name}")
        if error is None:
            result.check_returncode()
            report = json.loads(result.stdout)
            if (
                report["valid"] is not True
                or report["documentVersion"] != version
                or report["migrationNeeded"] is not migration_needed
            ):
                raise RuntimeError(f"{command} gave an unexpected report for {path.name}: {report}")
        elif result.returncode != 1 or json.loads(result.stderr) != {
            "code": "INVALID_OPERATION",
            "error": error,
            "status": "failed",
        }:
            raise RuntimeError(f"{command} gave an unexpected result for {path.name}: {result}")
    print(f"{path.name}: {error or 'accepted'} (input unchanged)")


def main(cli):
    capabilities = run_cli(cli, "--format-capabilities")
    capabilities.check_returncode()
    report = json.loads(capabilities.stdout)
    if report["documentVersion"] != 35 or report["containerVersion"] != 2:
        raise RuntimeError(f"Expected a schema-35 SKUPDOC v2 reader, got {report}")

    fixtures = Path(__file__).resolve().parents[1] / "fixtures"
    v26 = fixtures / "release-1.0.0-v26.sketchyup"
    v35 = fixtures / "reference-geo-v35.sketchyup"
    raw_v3 = fixtures / "raw-topology-v3.json"
    original_v26, original_v35, original_raw = (
        path.read_bytes() for path in (v26, v35, raw_v3)
    )
    raw_v36 = json.loads(original_raw)
    raw_v36["version"] = 36

    # Run even the controls on copies, so the CLI never receives repository paths.
    # The container mutations preserve the payload and its checksums. The v26
    # case also changes the floor and encoding, so it cannot isolate the token.
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        probe(cli, work / v26.name, original_v26, version=26)
        probe(cli, work / v35.name, original_v35, version=35)
        probe(cli, work / raw_v3.name, original_raw, version=3, migration_needed=True)
        probe(
            cli, work / "v26-wall-graph-manifest.sketchyup",
            with_unknown_feature(original_v26, change_v26_layout=True),
            error="Unsupported container field",
        )
        probe(
            cli, work / "v35-unknown-feature.sketchyup", with_unknown_feature(original_v35),
            error="Invalid required features",
        )
        probe(
            cli, work / "raw-version-v36.json", json.dumps(raw_v36).encode(),
            error="Unsupported document format, version, units or coordinate system",
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", nargs="?", type=Path, help="path to a trusted prior CLI")
    args = parser.parse_args()
    cli = args.cli
    if cli is None:
        configured = os.environ.get("SKETCHYUP_PRIOR_CLI")
        if not configured:
            print("SKETCHYUP_PRIOR_CLI not set; prior reader probe skipped")
            raise SystemExit(0)
        cli = Path(configured)
        if not cli.is_absolute():
            parser.error("SKETCHYUP_PRIOR_CLI must name an absolute path")
    cli = cli.absolute()
    if not cli.is_file() or not os.access(cli, os.X_OK):
        parser.error(f"expected an executable file at {cli}")
    main(cli)
