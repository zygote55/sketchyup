"""Offline regression tests for the matched compact replay and its scoring."""

from contextlib import contextmanager
from copy import deepcopy
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.append(str(Path(__file__).resolve().parents[1]))

from compact_run import CompactOracle, HISTORY_LABEL, TASK_ID, check_draft
from fixtures import digest, hash_bytes
from matched_wire import BASELINE_REQUEST_BYTES, traffic
from oracle import Rejected
from run_matched import compare, compare_repetitions
from transport import require


class DraftReads:
    """Serve independent live and staged inspection from a fixed private fixture."""

    document = "fixture-document"
    revision = "8"

    def __init__(self, fixture, scoring, edited):
        self.calls = []
        self.wire = self
        self.bucket = "candidate"
        self.fixture = fixture
        old = scoring["originalOuterWidth"]
        new = scoring["outerWidth"]
        self.live = {
            **{body: {"bounds": {"dimensions": [old, scoring["depth"], scoring["height"]]}}
               for body in fixture.windows},
            fixture.wall: {"volume": 5},
        }
        self.staged = deepcopy(self.live)
        self.staged[edited]["bounds"]["dimensions"][0] = new
        self.staged[fixture.glass] = {"bounds": {"dimensions": [
            scoring["clearWidth"], 0, scoring["height"] - 2 * scoring["member"],
        ]}}
        self.staged[fixture.wall]["volume"] -= (new - old) * scoring["height"] * scoring["wallThickness"]

    def scope(self):
        return {"documentId": self.document, "expectedRevision": self.revision}

    @contextmanager
    def account(self, bucket):
        self.bucket = bucket
        try:
            yield
        finally:
            self.bucket = "candidate"

    def __call__(self, name, request):
        require(name == "model.inspect" and self.bucket == "oracle", "Expected observational read")
        self.calls.append((name, request))
        query = request["query"]
        arguments = request["arguments"]
        staged = "draftHandle" in request
        scope = {key: value for key, value in request.items() if key not in ("query", "arguments")}
        require(scope == ({"draftHandle": "draft", "expectedVersion": 1} if staged else self.scope()),
                scope)
        if query == "entities.query":
            require(not staged and arguments == {"recursive": True, "includeHidden": True}, request)
            bodies = (self.fixture.wall, self.fixture.windows[1], self.fixture.glass,
                      self.fixture.windows[0])
            data = {"items": [{"ref": {"body": body}} for body in bodies],
                    "total": len(bodies), "nextCursor": None}
        elif query == "entity.resolve_body":
            require(staged, request)
            data = {"ref": {"body": arguments["body"], "versionMarker": "staged"}}
        else:
            require(query == "measure.entity" and arguments["space"] == "local", request)
            target = arguments["target"]
            require((target.get("versionMarker") == "staged") is staged, request)
            data = (self.staged if staged else self.live)[target["body"]]
        return {"query": query, "documentId": self.document,
                "revision": "9" if staged else self.revision, "data": data}


def measured_profile(seal_name, other, seal, reads=0):
    exchanges = [
        {"name": "server/discover", "group": "startup", "localRoundTripNs": other},
        {"name": "tools/list", "group": "startup", "localRoundTripNs": other},
        {"name": "model.summary", "group": "startup", "localRoundTripNs": other},
        {"name": seal_name, "group": "candidate", "localRoundTripNs": seal},
        {"name": seal_name, "group": "probes", "localRoundTripNs": 100},
        {"name": "save", "group": "probes", "localRoundTripNs": 200},
    ]
    exchanges.extend({"name": "inspect", "group": "candidate", "localRoundTripNs": 0}
                     for _ in range(reads))
    for exchange in exchanges:
        exchange.update(requestBytes=1, responseBytes=1)
    exchanges[1]["requestBytes"] = BASELINE_REQUEST_BYTES
    totals = dict(calls=len(exchanges),
                  requestBytes=sum(exchange["requestBytes"] for exchange in exchanges),
                  responseBytes=len(exchanges))
    wire = SimpleNamespace(exchanges=exchanges, totals=totals)
    return {"correctness": "passed", "mcp": traffic([wire])}


class MatchedTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.suite = json.loads(Path(__file__).with_name("suite.json").read_bytes())
        source = self.directory / "source.sketchyup"
        source.write_bytes(b"fixture")
        self.fixture = SimpleNamespace(source=source, document={"documentId": DraftReads.document,
                                                                "revision": "8"},
                                       windows=("72", "13"), glass="93", wall="41")
        self.oracle = CompactOracle(None, self.directory, self.suite, self.fixture)
        self.output = self.directory / "designated.sketchyup"

    def test_staged_reads_resolve_all_private_fixture_ids(self):
        client = DraftReads(self.fixture, self.oracle.frozen, self.fixture.windows[0])
        self.assertEqual(check_draft(client, self.oracle, "draft", 1), "passed")
        staged_bodies = [request["arguments"]["body"] for _, request in client.calls
                         if request["query"] == "entity.resolve_body"]
        self.assertEqual(staged_bodies, [*self.fixture.windows, self.fixture.glass, self.fixture.wall])
        self.assertFalse(self.output.exists())

    def test_staged_wrong_sibling_is_rejected_before_any_save(self):
        client = DraftReads(self.fixture, self.oracle.frozen, self.fixture.windows[1])
        with self.assertRaisesRegex(Rejected, "^staged window$"):
            check_draft(client, self.oracle, "draft", 1)
        self.assertTrue(client.calls)
        self.assertEqual({name for name, _ in client.calls}, {"model.inspect"})
        self.assertFalse(self.output.exists())

    def receipts(self):
        document = {"documentId": self.fixture.document["documentId"], "revision": "9"}
        payload = json.dumps(document).encode()
        manifest = json.dumps({
            **document,
            "chunks": [{"kind": "document", "bytes": str(len(payload)),
                        "offset": "0", "sha256": hash_bytes(payload)}],
        }).encode()
        self.output.write_bytes(b"SKUPDOC\0\x02\0\0\0" + struct.pack("<I", len(manifest))
                                + manifest + payload)
        commit = {
            "status": "committed", "documentId": document["documentId"], "baseRevision": "8",
            "result": {"transactionApiVersion": 1, "revision": "9",
                       "undo": {"commitRevision": "9", "assistant": False, "label": HISTORY_LABEL,
                                "taskId": TASK_ID, "request": self.suite["prompt"]},
                       "recipeOperations": [{"recipe": "window-resize-v1"}]},
        }
        save = {**document, "status": "saved", "sha256": digest(self.output)}
        return commit, save, document

    def assert_bad_save(self, commit, save):
        with patch("oracle.Wire") as wire:
            with self.assertRaisesRegex(Rejected, "^save evidence$"):
                self.oracle.saved(self.output, commit, save)
            wire.assert_not_called()

    def test_compact_receipts_reuse_frozen_preflight(self):
        commit, save, document = self.receipts()
        self.assertEqual(self.oracle.save_evidence(self.output, commit, save),
                         (9, [{"recipe": "window-resize-v1"}], document))
        self.assertIs(commit["result"]["undo"]["assistant"], False)
        result = commit["result"]
        for altered_commit, altered_save in (
            (None, save),
            (commit, []),
            ({**commit, "result": []}, save),
            ({**commit, "result": {**result, "undo": {}}}, save),
            ({**commit, "result": {**result, "recipeOperations": [None]}}, save),
            ({**commit, "baseRevision": "08"}, save),
            (commit, {**save, "revision": "8"}),
        ):
            with self.subTest(commit=altered_commit, save=altered_save):
                self.assert_bad_save(altered_commit, altered_save)

    def test_corrupt_native_container_is_rejected_even_with_matching_digest(self):
        commit, save, _ = self.receipts()
        image = self.output.read_bytes()
        for content in (image[:13], image[:-1], image[:-1] + b"x"):
            with self.subTest(content=content):
                self.output.write_bytes(content)
                self.assert_bad_save(commit, {**save, "sha256": digest(self.output)})

    def test_candidate_seal_timing_excludes_probes_and_preserves_whole_workflow(self):
        full = measured_profile("transaction.preview", other=10, seal=90)
        compact = measured_profile("model.preview", other=9, seal=10)
        summary = compare([{"case": "replay", "full": full, "compact": compact}], 1)
        workload = summary["candidateWorkload"]
        self.assertEqual(workload["sealRoundTripNs"]["full"], 90)
        self.assertEqual(workload["localRoundTripWithoutSealNs"]["full"], 30)
        self.assertEqual(workload["localRoundTripNs"]["full"], 120)
        self.assertEqual(full["mcp"]["totals"]["localRoundTripNs"], 420)
        self.assertEqual(full["mcp"]["probes"]["calls"], compact["mcp"]["probes"]["calls"])
        self.assertTrue(summary["localRoundTripGatePassed"])
        self.assertFalse(summary["localRoundTripWithoutSealGatePassed"])

    def test_repetitions_charge_slow_seals_and_require_every_scripted_pass(self):
        full = measured_profile("transaction.preview", other=10, seal=90, reads=5)
        compact = measured_profile("model.preview", other=9, seal=10)
        good = [{"case": "replay", "full": full, "compact": compact}]
        slow = deepcopy(good)
        slow[0]["compact"] = measured_profile("model.preview", other=9, seal=160)
        summary = compare_repetitions([good, slow, good], 1)
        self.assertEqual(summary["candidateWorkload"]["localRoundTripNs"]["compact"], 261)
        self.assertEqual(summary["repetitions"][1]["sealRoundTripNs"]["compact"], 160)
        self.assertFalse(summary["localRoundTripGatePassed"])
        self.assertTrue(summary["scriptedCallTargetMet"])

        extra_calls = deepcopy(good)
        extra_calls[0]["compact"] = measured_profile("model.preview", other=9, seal=10, reads=3)
        summary = compare_repetitions([good, extra_calls, good], 1)
        self.assertTrue(summary["localRoundTripGatePassed"])
        self.assertGreater(summary["candidateWorkload"]["calls"]["reductionPercent"], 30)
        self.assertFalse(summary["scriptedCallTargetMet"])

        failed = deepcopy(good)
        failed[0]["compact"]["correctness"] = "failed"
        self.assertFalse(compare_repetitions([good, failed, good], 1)["correctnessGatePassed"])


if __name__ == "__main__":
    unittest.main()
