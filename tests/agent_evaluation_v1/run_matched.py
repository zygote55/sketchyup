#!/usr/bin/env python3
"""Compare full and compact external MCP using the frozen offline v1 cases."""

import argparse
from dataclasses import replace
from functools import partial
import json
from pathlib import Path
import shutil
import statistics
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.append(str(Path(__file__).resolve().parents[1]))

from compact_run import run_case as run_compact
from fixtures import check_seed_coverage, digest, make_fixture
from matched_wire import (BASELINE_PROTOCOL, BASELINE_REQUEST_BYTES, BASELINE_RESPONSE_BYTES,
                          MeteredWire, traffic)
import oracle
import run as full
from transport import require


class FullOracle(oracle.Oracle):
    def draft(self, model, draft, revision):
        wire = model.request.wire
        wire.measurement_account = "oracle"
        try:
            super().draft(model, draft, revision)
        finally:
            wire.measurement_account = None


def attempt(run_case):
    try:
        return run_case()
    except subprocess.CalledProcessError as error:
        return {"correctness": "failed", "error": error.stderr.decode(errors="replace").strip()}
    except Exception as error:
        return {"correctness": "failed", "error": f"{type(error).__name__}: {error}"}


def measure_case(cli, history, root, suite, case, profile_order):
    setup = root / "setup"
    setup.mkdir(mode=0o700)
    fixture = make_fixture(cli, setup, case, suite)
    row = {"type": "case", "case": case["name"], "seed": case["seed"],
           "expected": case["expect"], "fixtureSha256": digest(fixture.source),
           "profileOrder": profile_order}
    for profile in profile_order:
        directory = root / profile
        directory.mkdir(mode=0o700)
        copied = directory / fixture.source.name
        shutil.copyfile(fixture.source, copied)
        require(digest(copied) == row["fixtureSha256"], "Matched fixture copy differs")
        matched_fixture = replace(fixture, source=copied)
        mcp, oracle_sessions = [], []
        candidate_probes = {
            "locked": ("transaction.apply", "transaction.abort"),
            "refused-save": ("document.save",),
        }
        wire_factory = partial(MeteredWire, ledger=mcp,
                               candidate_probes=candidate_probes.get(case["expect"], ()))
        oracle_factory = partial(MeteredWire, ledger=oracle_sessions)
        with patch.object(oracle, "Wire", oracle_factory):
            if profile == "full":
                with (patch.object(full, "Wire", wire_factory),
                      patch.object(full, "Oracle", FullOracle),
                      patch.object(full, "make_fixture", return_value=matched_fixture)):
                    measured = attempt(lambda: full.run_case(cli, history, directory, suite, case))
                if "correctness" not in measured:
                    raw_fields = {"case", "seed", "outcome", "discovery", "fullMcp",
                                  "candidateMcp", "overheadMcp"}
                    measured = {"correctness": "passed", "outcome": measured["outcome"],
                                "metrics": {key: value for key, value in measured.items()
                                            if key not in raw_fields}}
            else:
                measured = attempt(lambda: run_compact(cli, history, directory, suite, case,
                                                       matched_fixture, wire_factory))
        result = {**measured, "mcp": traffic(mcp), "oracleSession": traffic(oracle_sessions)}
        task = task_traffic(result)
        result["candidateLocalRoundTripNs"] = {
            "total": task["localRoundTripNs"],
            "seal": task["sealRoundTripNs"],
            "other": task["localRoundTripWithoutSealNs"],
        }
        row[profile] = result
    return row


def percent_reduction(full_value, compact_value):
    if full_value:
        return round(100 * (full_value - compact_value) / full_value, 3)
    return None


def task_traffic(result):
    # Candidate task traffic includes required startup and the lazy schema lookup.
    # Probes and independent oracle observations have separate counters.
    mcp = result["mcp"]
    task = {key: sum(mcp[group][key] for group in ("startup", "candidate", "schemas"))
            for key in mcp["totals"]}
    task["sealRoundTripNs"] = mcp["candidateSeal"]["localRoundTripNs"]
    task["localRoundTripWithoutSealNs"] = task["localRoundTripNs"] - task["sealRoundTripNs"]
    return task


def workload_summary(rows):
    if not rows:
        return {}
    tasks = [(task_traffic(row["full"]), task_traffic(row["compact"])) for row in rows]
    workload = {}
    for key in ("calls", "requestBytes", "responseBytes", "localRoundTripNs", "sealRoundTripNs",
                "localRoundTripWithoutSealNs", "exactWriteRetries"):
        full_total = sum(pair[0][key] for pair in tasks)
        compact_total = sum(pair[1][key] for pair in tasks)
        reductions = [percent_reduction(pair[0][key], pair[1][key]) for pair in tasks if pair[0][key]]
        workload[key] = {"full": full_total, "compact": compact_total,
                         "reductionPercent": percent_reduction(full_total, compact_total)}
        if reductions:
            workload[key]["perCasePercent"] = {"min": min(reductions),
                                                "median": statistics.median(reductions),
                                                "max": max(reductions)}
    return workload


def compare(rows, suite_size):
    local_rtt_target = 30
    common = [row for row in rows if row["full"]["correctness"] == row["compact"]["correctness"]
              == "passed"]
    observed = [row for row in rows if row["full"]["correctness"] == "passed"
                and row["compact"]["correctness"] != "failed"]
    startup = []
    for row in rows:
        for profile in ("full", "compact"):
            for catalog in row[profile]["mcp"]["catalogs"]:
                if catalog["completedCalls"] == 1:
                    require(catalog["requestBytes"] == BASELINE_REQUEST_BYTES,
                            "Catalog request differs from R120 framing")
        full_start = row["full"]["mcp"]["startup"]
        compact_start = row["compact"]["mcp"]["startup"]
        compact_connections = row["compact"]["mcp"]["startupConnections"]
        complete = all(side["completedCalls"] >= 3 for side in (full_start, compact_start))
        if complete:
            largest = max(c["responseBytes"] for c in compact_connections)
            startup.append({
                "case": row["case"],
                "maxCompactConnectionResponseBytes": largest,
                "vsR120Percent": percent_reduction(BASELINE_RESPONSE_BYTES, largest),
                "vsMatchedFullPercent": percent_reduction(full_start["responseBytes"],
                                                          compact_start["responseBytes"]),
                "gatePassed": (largest * 5 <= BASELINE_RESPONSE_BYTES
                               and compact_start["responseBytes"] * 5 <= full_start["responseBytes"]),
            })
    workload = workload_summary(common)
    return {
        "type": "summary",
        "offline": True,
        "completeSuiteSelected": len(rows) == suite_size,
        "historyProvenance": "Full uses the frozen assistant marker; compact validates launcher-owned history",
        "localTrafficExclusions": "Fixture creation, independent oracle sessions and engine history witness",
        "transport": "external MCP",
        "providerReportedTokens": "unmeasured",
        "liveProviderLatency": "unmeasured",
        "historicalDiscovery": {"release": "1.9.0", "method": "tools/list", "requestId": 3,
                                "protocolVersion": BASELINE_PROTOCOL,
                                "requestBytes": BASELINE_REQUEST_BYTES,
                                "responseBytes": BASELINE_RESPONSE_BYTES},
        "startup": startup,
        "discoveryGatePassed": len(startup) == len(rows) and all(r["gatePassed"] for r in startup),
        "correctnessGatePassed": len(common) == len(rows),
        "scoredCases": {profile: {status: sum(row[profile]["correctness"] == status for row in rows)
                                  for status in ("passed", "incomplete", "failed")}
                        for profile in ("full", "compact")},
        "matchedCompletedCases": [row["case"] for row in common],
        "candidateWorkload": workload,
        "observedWorkloadCases": [row["case"] for row in observed],
        "observedWorkload": workload_summary(observed),
        "scriptedCallTargetPercent": 30,
        "scriptedCallTargetMet": (len(common) == len(rows)
                                  and workload.get("calls", {}).get("reductionPercent", 0) >= 30),
        "localRoundTripTargetPercent": local_rtt_target,
        "localRoundTripGatePassed": (
            len(common) == len(rows)
            and workload.get("localRoundTripNs", {}).get("reductionPercent", 0) >= local_rtt_target),
        "localRoundTripWithoutSealTargetPercent": local_rtt_target,
        "localRoundTripWithoutSealGatePassed": (
            len(common) == len(rows)
            and workload.get("localRoundTripWithoutSealNs", {}).get("reductionPercent", 0)
            >= local_rtt_target),
        "localRoundTripDefinition": "Client stdio send through parsed reply, summed over completed calls",
        "sealRoundTripDefinition": (
            "Candidate transaction.preview or model.preview RTT only. "
            "Full re-prepares the transaction at seal. Compact reuses the original stage."),
    }


def compare_repetitions(runs, suite_size):
    if len(runs) == 1:
        return compare(runs[0], suite_size)
    # Charge every exchange, including slow seals. Only elapsed times are pooled
    # for gating. A failure of any deterministic check fails the entire series.
    summary = compare([row for run in runs for row in run], suite_size * len(runs))
    summary["repetitions"] = []
    for run in runs:
        result = compare(run, suite_size)
        checks = {key: result[key] for key in ("completeSuiteSelected", "correctnessGatePassed",
                                               "discoveryGatePassed", "scriptedCallTargetMet")}
        for key, passed in checks.items():
            summary[key] &= passed
        summary["repetitions"].append({
            **checks,
            "localRoundTripNs": result["candidateWorkload"].get("localRoundTripNs"),
            "sealRoundTripNs": result["candidateWorkload"].get("sealRoundTripNs"),
        })
    return summary


def measure_suite(cli, history, suite, requested, repeat, repetitions):
    rows = []
    with tempfile.TemporaryDirectory(prefix="sketchyup-r156-") as temporary:
        for index, case in enumerate(suite["cases"]):
            if requested and case["name"] not in requested:
                continue
            directory = Path(temporary) / case["name"]
            directory.mkdir(mode=0o700)
            order = ("full", "compact") if (index + repeat) % 2 == 0 else ("compact", "full")
            row = measure_case(cli, history, directory, suite, case, order)
            if repetitions > 1:
                row["repetition"] = repeat + 1
            rows.append(row)
            print(json.dumps(row, sort_keys=True), flush=True)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--history", required=True, type=Path, help="Engine undo/redo witness")
    parser.add_argument("--case", action="append", help="Run selected frozen cases for diagnosis")
    parser.add_argument("--require-nonseal-target", action="store_true",
                        help="Also require 30%% lower RTT after removing both profiles' seal calls")
    parser.add_argument("--repetitions", type=int, default=1,
                        help="Run a fixed number of matched suites and gate the combined RTT")
    args = parser.parse_args()
    if args.repetitions < 1:
        parser.error("--repetitions must be positive")
    require(digest(full.SUITE_PATH) == full.SUITE_SHA256, "Frozen suite changed")
    suite = json.loads(full.SUITE_PATH.read_bytes())
    require(suite["version"] == 1 and suite["protocolVersion"] == BASELINE_PROTOCOL,
            "Unexpected frozen suite version")
    check_seed_coverage(suite["cases"])
    requested = set(args.case or ())
    require(requested <= {case["name"] for case in suite["cases"]}, "Unknown frozen case")
    cli, history = args.cli.resolve(strict=True), args.history.resolve(strict=True)
    runs = [measure_suite(cli, history, suite, requested, repeat, args.repetitions)
            for repeat in range(args.repetitions)]
    summary = compare_repetitions(runs, len(suite["cases"]))
    print(json.dumps(summary, sort_keys=True), flush=True)
    # The roadmap measures complete workflows. Always report the separate
    # sensitivity analysis so sealing costs cannot be mistaken for wire savings.
    gates = ["correctnessGatePassed", "discoveryGatePassed", "scriptedCallTargetMet",
             "localRoundTripGatePassed"]
    if args.require_nonseal_target:
        gates.append("localRoundTripWithoutSealGatePassed")
    return 0 if all(summary[gate] for gate in gates) else 1


if __name__ == "__main__":
    sys.exit(main())
