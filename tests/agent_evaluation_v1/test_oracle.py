"""Negative tests for the R134 oracle using real local full-v1 receipts."""

import argparse
from copy import deepcopy
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from fixtures import command, digest, hash_bytes, make_fixture, native_model, native_parts
from oracle import Oracle, Rejected, indexed
from transport import Model, Wire


class OracleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory(prefix="sketchyup-r134-oracle-")
        cls.addClassCleanup(temporary.cleanup)
        cls.directory = Path(temporary.name)
        cls.suite = json.loads(Path(__file__).with_name("suite.json").read_bytes())
        fixture_case = next(case for case in cls.suite["cases"] if case["fixture"] == "shipped")
        cls.fixture = make_fixture(cls.cli, cls.directory, fixture_case, cls.suite)
        cls.oracle = Oracle(cls.cli, cls.directory, cls.suite, cls.fixture)
        cls.output, cls.commit, cls.save = cls.publish("single", [1.4])
        cls.document = native_model(cls.output)

    @classmethod
    def publish(cls, name, widths):
        output = cls.directory / f"{name}.sketchyup"
        with Wire(cls.cli, cls.directory, "session", cls.suite["protocolVersion"],
                  source=cls.fixture.source, output=output, outcomes=name) as wire:
            model = Model(wire.request)
            draft = model.begin(dict(label="Resize one front window", assistant=True,
                                     taskId="offline-window-v1", request=cls.suite["prompt"]))
            model.apply(draft, [command("assembly.window.resize", body=cls.fixture.windows[0],
                                        scope="instance", width=width) for width in widths])
            commit = model.commit(model.seal(draft))
            return output, commit, model.save()

    def preflight_rejection(self, path, commit, save):
        with patch("oracle.Wire") as wire:
            with self.assertRaisesRegex(Rejected, "^save evidence$"):
                self.oracle.saved(path, commit, save)
            wire.assert_not_called()

    def rewritten_output(self, name, *, manifest_fields=None, document_fields=None):
        header, manifest, document = native_parts(self.output)
        document.update(document_fields or {})
        manifest.update(manifest_fields or {})
        payload = json.dumps(document, separators=(",", ":")).encode()
        manifest["chunks"][0].update(bytes=str(len(payload)), sha256=hash_bytes(payload))
        encoded = json.dumps(manifest, separators=(",", ":")).encode()
        path = self.directory / f"{name}.sketchyup"
        path.write_bytes(header + struct.pack("<I", len(encoded)) + encoded + payload)
        return path, {**self.save, "sha256": digest(path)}

    def test_real_single_resize_is_accepted(self):
        self.assertEqual(self.oracle.saved(self.output, self.commit, self.save)["outerWidth"], 1.4)

    def test_missing_or_malformed_commit_and_save(self):
        commit, save = self.commit, self.save
        result = commit["result"]
        cases = {
            "missing commit": (None, save),
            "missing save": (commit, None),
            "aborted commit": ({**commit, "status": "aborted"}, save),
            "failed save": (commit, {**save, "status": "failed"}),
            "malformed result": ({**commit, "result": []}, save),
            "malformed undo": ({**commit, "result": {**result, "undo": None}}, save),
            "malformed operation": ({**commit, "result": {**result, "recipeOperations": [None]}},
                                    save),
            "noncanonical commit revision": ({**commit, "result": {**result, "revision": "02"}},
                                             save),
            "wrong commit baseline": ({**commit, "baseRevision": "0"}, save),
            "wrong saved revision": (commit, {**save, "revision": self.fixture.document["revision"]}),
            "wrong commit document": ({**commit, "documentId": "other"}, save),
            "wrong saved document": (commit, {**save, "documentId": "other"}),
            "wrong digest": (commit, {**save, "sha256": "0" * 64}),
        }
        for label, (commit_receipt, save_receipt) in cases.items():
            with self.subTest(label=label):
                self.preflight_rejection(self.output, commit_receipt, save_receipt)

    def test_missing_corrupted_or_truncated_file(self):
        missing = self.directory / "missing.sketchyup"
        self.preflight_rejection(missing, self.commit, self.save)
        image = self.output.read_bytes()
        for label, content in {
            "short header": image[:13],
            "truncated payload": image[:-1],
            "corrupt payload": image[:-1] + bytes([image[-1] ^ 1]),
            "invalid container version": image[:8] + b"\0" * 4 + image[12:],
        }.items():
            with self.subTest(label=label):
                path = self.directory / "tampered.sketchyup"
                path.write_bytes(content)
                # Even a matching outer digest cannot validate native integrity.
                self.preflight_rejection(path, self.commit, {**self.save, "sha256": digest(path)})

    def test_file_lineage_is_independent_of_receipt_metadata(self):
        for field, value in (("documentId", "other"), ("revision", "200")):
            for sections in (("document_fields",), ("manifest_fields",),
                             ("document_fields", "manifest_fields")):
                with self.subTest(field=field, sections=sections):
                    path, save = self.rewritten_output(
                        "wrong-lineage", **{section: {field: value} for section in sections})
                    self.preflight_rejection(path, self.commit, save)

    def test_engine_rejects_checksum_valid_but_undecodable_document(self):
        path, save = self.rewritten_output("invalid-document", document_fields={"bodies": [None]})
        with self.assertRaisesRegex(Rejected, "^save evidence$"):
            self.oracle.saved(path, self.commit, save, label="invalid-document")

    def test_repeated_resize_in_a_single_draft(self):
        output, commit, save = self.publish("double", [1.3, 1.4])
        self.assertEqual(int(commit["result"]["revision"]), self.oracle.base_revision + 1)
        self.assertEqual([row["outerWidth"] for row in commit["result"]["recipeOperations"]],
                         [1.3, 1.4])
        reopened, measured = self.oracle.reopen(output, 1.4, "double")
        self.assertEqual(measured["outerWidth"], 1.4)
        self.oracle.preserved(reopened)
        with self.assertRaisesRegex(Rejected, "^resize count$"):
            self.oracle.saved(output, commit, save)

    def test_frame_and_glass_face_appearance_is_preserved(self):
        mapping = {
            "origin": [0, 0, 0], "uGradient": [1, 0, 0],
            "vGradient": [0, 0, 1], "offset": [0, 0],
        }
        for role in ("frame", "glass"):
            for field, value in {
                "faceMaterials": ["1", "1"],
                "faceColors": [1, 0, 0],
                "faceTextureMappings": [None, mapping],
            }.items():
                with self.subTest(role=role, field=field):
                    document = deepcopy(self.document)
                    instance = indexed(document["instances"], "root")[self.fixture.windows[0]]
                    definition = indexed(document["definitions"])[instance["definition"]]
                    member = next(item for item in definition["members"]
                                  if item["properties"].get("recipe.role") == role)
                    member[field]["1"] = value
                    with self.assertRaisesRegex(Rejected, f"^Frame or glass {field} changed$"):
                        self.oracle.preserved(document)

    def test_sibling_placement_and_definition_are_preserved(self):
        sibling = self.fixture.windows[1]
        document = deepcopy(self.document)
        instance = indexed(document["instances"], "root")[sibling]
        instance["members"] = {}
        with self.assertRaisesRegex(Rejected, "^Sibling or unrelated instance changed$"):
            self.oracle.preserved(document)

        document = deepcopy(self.document)
        instance = indexed(document["instances"], "root")[sibling]
        definition = indexed(document["definitions"])[instance["definition"]]
        member = next(item for item in definition["members"]
                      if item["properties"].get("recipe.role") == "glass")
        member["faceColors"]["1"] = [1, 0, 0]
        with self.assertRaisesRegex(Rejected, "^Resize must make only the selected instance unique$"):
            self.oracle.preserved(document)

    def test_postcondition_failures_and_harness_errors_are_distinct(self):
        with self.assertRaisesRegex(Rejected, "^clear aperture$"):
            self.oracle.dimensions({"bounds": None}, [1, 0, 1], "clear aperture")
        with self.assertRaisesRegex(Rejected, "^clear aperture$"):
            self.oracle.dimensions({"bounds": {"dimensions": [2, 0, 1]}},
                                   [1, 0, 1], "clear aperture")
        with self.assertRaises(KeyError):
            self.oracle.dimensions({}, [1, 0, 1], "clear aperture")
        with patch("oracle.Wire", side_effect=RuntimeError("transport failure")):
            with self.assertRaisesRegex(RuntimeError, "^transport failure$"):
                self.oracle.saved(self.output, self.commit, self.save)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    args, unittest_args = parser.parse_known_args()
    OracleTests.cli = args.cli.resolve(strict=True)
    unittest.main(argv=[__file__, *unittest_args])
