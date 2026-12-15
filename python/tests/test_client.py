"""Offline subprocess tests for the installed package's compact protocol client."""

import argparse
import json
from pathlib import Path
import shlex
import sys
import tempfile
import time
import unittest

from sketchyup_client import (Client, CompatibilityError, Identity, OutcomeUnconfirmed,
                              ProtocolError, RpcError, ToolError, TransportError,
                              step, step_output, target_ref)


VERSION = "2026-07-28"
DOCUMENT = "a" * 32
BASE = {"documentId": DOCUMENT, "epoch": "1", "requestId": "51"}
PAIR = {**BASE, "payloadHash": "b" * 64}
READS = ("model.summary", "model.inspect", "model.find", "tools.search", "tools.describe")
EDITS = ("model.draft_begin", "model.create", "model.modify", "model.check",
         "model.preview", "model.discard", "model.commit", "model.status", "model.reconcile")


def diagnostic(code, path=""):
    return {
        "code": code, "message": code, "path": path, "details": {},
        "effects": {"evaluation": "not_started", "draft": "unchanged",
                    "publication": "unchanged", "outcome": "unchanged"},
    }


class Mock:
    def __init__(self, launch):
        self.launch = launch
        self.mode = launch.input.read_text()
        self.events = launch.input.with_suffix(".log")
        self.receipt = launch.outcomes / "receipt.json" if launch.outcomes else None
        self.calls = {}
        self.version = 0

    def exchange(self, method, params):
        assert params.pop("_meta") == {
            "io.modelcontextprotocol/protocolVersion": VERSION,
            "io.modelcontextprotocol/clientCapabilities": {},
        }
        if method == "server/discover":
            if self.mode == "timeout":
                time.sleep(60)
            return {
                "supportedVersions": ["2025-11-25" if self.mode == "version" else VERSION],
                "capabilities": {"tools": {}},
                **({"compactVersion": 2} if self.mode == "schema" else {}),
            }
        automate = self.launch.profile == "automate"
        save = self.launch.output is not None
        if method == "tools/list":
            tools = list(READS)
            if automate:
                tools.extend(EDITS)
            if save:
                tools.append("model.save")
            if self.mode == "catalog":
                tools.remove("model.inspect")
            if self.mode == "leak":
                tools.append("model.commit")
            return {"resultType": "complete",
                    "tools": [{"name": name, "inputSchema": {}} for name in tools]}
        assert method == "tools/call"
        name = params["name"]
        args = params["arguments"]
        with self.events.open("a") as log:
            log.write(json.dumps([name, args]) + "\n")
        result = self.tool(name, args, automate, save)
        return {"resultType": "complete", "isError": "code" in result,
                "structuredContent": result}

    def tool(self, name, args, automate, save):
        if name == "model.summary":
            return {
                "binding": "file", "profile": self.launch.profile,
                "documentId": DOCUMENT, "revision": "12" if self.launch.recover_latest else "11",
                "epoch": "1",
                "grants": {"inspect": True, "automate": automate, "save": save,
                           "image": self.mode == "grant", "export": False},
            }
        if name == "tools.describe":
            return {"name": args["name"]}
        if name == "tools.search":
            return self.page(args, "q_", {})
        if name == "model.find":
            assert args["documentId"] == DOCUMENT and args["expectedRevision"] == "11"
            return self.page(args, "f_", {"targetHandle": "t_window"})
        if name == "model.inspect":
            assert args["expectedRevision"] == "11"
            return {"data": self.page(args["arguments"], "i_", {})}
        if name == "model.draft_begin":
            if args["expectedRevision"] != "11":
                return diagnostic("STALE_REVISION", "/expectedRevision")
            return {"status": "draft", "draftHandle": "d_1", "stageVersion": 0,
                    "baseRevision": "11", "expiresInMs": 1000}
        if name in ("model.create", "model.modify", "model.check"):
            return self.append(name, args)
        if name == "model.preview":
            assert args == {"draftHandle": "d_1", "expectedVersion": self.version}
            return {"status": "sealed", **PAIR, "stageVersion": self.version,
                    "draftHandle": "d_1", "baseRevision": "11"}
        if name == "model.save":
            assert args == {"documentId": DOCUMENT, "expectedRevision": "12"}
            return diagnostic("SAVE_FAILED")
        if name == "model.discard" and args == {"draftHandle": "d_1"}:
            return {"status": "discarded", **args}
        assert args == PAIR, (name, args)
        return self.durable(name)

    def page(self, args, prefix, item):
        assert args["limit"] == 1
        token = prefix + "2"
        if "cursor" not in args:
            return {"items": [dict(item, name="first")], "nextCursor": token}
        if self.mode == "rpc":
            raise RpcError({"code": -32602, "message": "mock refusal"})
        if args["cursor"] != token:
            return diagnostic("INVALID_CURSOR", "/cursor")
        return {"items": [dict(item, name="second")],
                "nextCursor": token if self.mode == "loop" else None}

    def append(self, name, args):
        if self.mode == "expired":
            return diagnostic("TRANSACTION_EXPIRED", "/draftHandle")
        operation = args["operationId"]
        replayed = operation in self.calls
        if replayed:
            old_request, version = self.calls[operation]
            if old_request != (name, args):
                return diagnostic("REQUEST_CONFLICT", "/operationId")
        else:
            if args["expectedVersion"] != self.version:
                return diagnostic("STALE_STAGE_VERSION", "/expectedVersion")
            self.version += 1
            version = self.version
            self.calls[operation] = ((name, args), version)
        return {"status": "draft", "draftHandle": "d_1", "operationId": operation,
                "stageVersion": version, "currentVersion": self.version, "replayed": replayed}

    def durable(self, name):
        if name == "model.commit":
            outcome = {"status": "committed", **PAIR, "baseRevision": "11",
                       "result": {"revision": "12", "created": []}}
            self.receipt.parent.mkdir(parents=True, exist_ok=True)
            self.receipt.write_text(json.dumps(outcome))
            if self.mode == "lost":
                assert not self.launch.recover_latest
                sys.exit(0)
            return outcome
        if name == "model.discard":
            return {"status": "aborted", **PAIR, "baseRevision": "11",
                    "result": {"reason": "CANCELED"}}
        assert name in ("model.status", "model.reconcile")
        if name == "model.reconcile" and self.mode == "io_failure":
            failure = diagnostic("IO_FAILURE")
            failure["effects"].update(outcome="unknown", publication="unknown")
            return failure
        if self.receipt.exists():
            assert self.mode != "lost" or self.launch.recover_latest
            return json.loads(self.receipt.read_text())
        return {"status": "unknown", **BASE, "reconciliationRequired": True}


def serve():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mcp", action="store_true", required=True)
    parser.add_argument("--profile", choices=("inspect", "automate"), required=True)
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--outcomes", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--recover-latest", action="store_true")
    mock = Mock(parser.parse_args())
    for line in sys.stdin:
        request = json.loads(line)
        reply = {"jsonrpc": "2.0", "id": request["id"]}
        try:
            reply["result"] = mock.exchange(request["method"], request["params"])
        except RpcError as error:
            reply["error"] = {"code": error.code, "message": str(error)}
        print(json.dumps(reply), flush=True)


class ClientTests(unittest.TestCase):
    def setUp(self):
        sandbox = tempfile.TemporaryDirectory(prefix="compact client ")
        self.addCleanup(sandbox.cleanup)
        directory = Path(sandbox.name)
        self.cli = directory / "mock CLI"
        argv = shlex.join([sys.executable, "-B", str(Path(__file__).resolve()), "serve"])
        self.cli.write_text(f'#!/bin/sh\nexec {argv} "$@"\n')
        self.cli.chmod(0o755)
        self.source = directory / "input model"
        self.output = directory / "output model"
        self.outcomes = directory / "outcome store"
        self.identity = Identity.from_wire(PAIR)

    def client(self, mode="", **options):
        self.source.write_text(mode)
        return Client(self.source, cli=self.cli, **options)

    def automate(self, mode="", **options):
        return self.client(mode, profile="automate", outcomes=self.outcomes, **options)

    def events(self):
        return [json.loads(line) for line in self.source.with_suffix(".log").read_text().splitlines()]

    def test_handshake_refusals(self):
        for mode in ("version", "schema", "catalog", "grant", "leak"):
            with self.subTest(mode=mode), self.assertRaises(CompatibilityError):
                self.client(mode)

    def test_discovery_reads_and_pages(self):
        with self.client() as client:
            self.assertNotIn("model.commit", client.tools)
            self.assertEqual(client.describe("model.find")["name"], "model.find")
            self.assertEqual(client.summary()["revision"], "11")
            for iterator in (client.search_pages(limit=1, kind="query"),
                             client.find_pages(expected_revision="11", limit=1),
                             client.inspect_pages("entities.query", expected_revision="11", limit=1)):
                names = [(page.get("data", page))["items"][0]["name"] for page in iterator]
                self.assertEqual(names, ["first", "second"])
            with self.assertRaises(ToolError) as caught:
                client.search(limit=1, cursor="expired")
            self.assertEqual((caught.exception.code, caught.exception.path),
                             ("INVALID_CURSOR", "/cursor"))
            with self.assertRaises(CompatibilityError):
                client.commit(self.identity)

    def test_loop_and_rpc_error(self):
        for mode, error in (("loop", ProtocolError), ("rpc", RpcError)):
            with self.subTest(mode=mode), self.client(mode) as client:
                with self.assertRaises(error):
                    list(client.search_pages(limit=1))
                self.assertEqual(client.summary()["revision"], "11")

    def test_stale_revision_and_expired_draft(self):
        with self.automate("expired") as client:
            with self.assertRaises(ToolError) as stale:
                client.begin("10")
            self.assertEqual(stale.exception.code, "STALE_REVISION")
            draft = client.begin("11", ttl_seconds=1)
            with self.assertRaises(ToolError) as expired:
                draft.append("create", [step("panel", "geometry.face", loops=[])],
                             expected_version=0, operation_id="create")
            self.assertEqual(expired.exception.code, "TRANSACTION_EXPIRED")
            self.assertEqual(draft.stage_version, 0)
        self.assertNotIn("model.commit", [name for name, _ in self.events()])

    def test_explicit_steps_retry_seal_and_cancel(self):
        with self.automate() as client:
            draft = client.begin("11")
            find = client.find(expected_revision="11", limit=1)
            body = target_ref(find["items"][0])
            ref = step_output("panel", "body")
            create = [step("panel", "geometry.face", loops=[]),
                      step("area", "assert.measurement", body=ref, metric="area",
                           expected=1, tolerance=0.001, space="world")]
            modify = [step("resize", "assembly.window.resize", body=body, width=1.4)]
            first = draft.append("create", create, expected_version=0, operation_id="create")
            self.assertFalse(first["replayed"])
            draft.append("modify", modify, expected_version=1, operation_id="modify")
            replay = draft.append("create", create, expected_version=0, operation_id="create")
            self.assertTrue(replay["replayed"])
            self.assertEqual((replay["stageVersion"], draft.stage_version), (1, 2))
            with self.assertRaises(ToolError) as conflict:
                draft.append("create", create, expected_version=2, operation_id="create")
            self.assertEqual(conflict.exception.code, "REQUEST_CONFLICT")
            self.assertEqual(draft.seal(2), self.identity)
            self.assertEqual(draft.abort()["status"], "aborted")
            self.assertEqual(client.begin("11").abort()["status"], "discarded")
        events = self.events()
        self.assertEqual(next(args["steps"] for name, args in events if name == "model.create"), create)
        self.assertNotIn("model.commit", [name for name, _ in events])

    def test_lost_commit_reply_reconcile_and_save_failure(self):
        with self.automate("lost") as original:
            draft = original.begin("11")
            draft.append("create", [step("panel", "geometry.face", loops=[])],
                         expected_version=0, operation_id="create")
            identity = draft.seal(1)
            with self.assertRaises(OutcomeUnconfirmed) as lost:
                original.commit(identity)
            self.assertEqual(lost.exception.identity, identity)
        saved_identity = Identity.from_wire(json.loads(json.dumps(identity.to_wire())))
        with self.automate("lost", output=self.output, recover_latest=True) as recovered:
            outcome = recovered.status(saved_identity)
            self.assertEqual(outcome["status"], "committed")
            self.assertEqual(recovered.reconcile(saved_identity), outcome)
            with self.assertRaises(ToolError) as save:
                recovered.save(outcome["result"]["revision"])
            self.assertEqual(save.exception.code, "SAVE_FAILED")
            self.assertEqual(recovered.status(saved_identity), outcome)
        self.assertEqual([name for name, _ in self.events()].count("model.commit"), 1)
        self.assertFalse(self.output.exists())

    def test_uncertain_reconciliation_keeps_identity(self):
        with self.automate("io_failure") as client:
            with self.assertRaises(OutcomeUnconfirmed) as pending:
                client.reconcile(self.identity)
            self.assertEqual(pending.exception.identity, self.identity)
        self.assertNotIn("model.commit", [name for name, _ in self.events()])

    def test_unknown_outcome_is_observable(self):
        with self.automate() as client:
            self.assertEqual(client.status(self.identity)["status"], "unknown")
            self.assertTrue(client.reconcile(self.identity)["reconciliationRequired"])

    def test_timeout_and_missing_executable(self):
        with self.assertRaisesRegex(TransportError, "Timed out"):
            self.client("timeout", timeout=0.25)
        with self.assertRaisesRegex(TransportError, "Could not start"):
            Client(self.source, cli=self.cli.with_suffix(".missing"))


if __name__ == "__main__":
    if sys.argv[1:] and sys.argv[1] == "serve":
        sys.argv.pop(1)
        serve()
    else:
        unittest.main()
