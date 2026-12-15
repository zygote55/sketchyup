"""Score engine observations against fixture lineage and frozen dimensions."""

import json
import math
import re
import struct

from fixtures import digest, native_model, native_parts
from transport import Model, Refused, StreamClosed, Wire, require


class Rejected(AssertionError):
    """A scored postcondition failed."""


def check(condition, reason):
    if not condition:
        raise Rejected(reason)


def revision_number(value):
    # Native and full-v1 wire revisions are canonical unsigned 64-bit strings.
    check(isinstance(value, str) and re.fullmatch(r"0|[1-9][0-9]{0,19}", value),
          "save evidence")
    number = int(value)
    check(number < 2**64, "save evidence")
    return number


def near(actual, expected, tolerance):
    return len(actual) == len(expected) and all(
        math.isclose(value, wanted, rel_tol=0, abs_tol=tolerance)
        for value, wanted in zip(actual, expected)
    )


def indexed(records, key="id"):
    return {record[key]: record for record in records}


def scene(document):
    # History navigation can raise revision and allocator high-water marks.
    return {key: value for key, value in document.items()
            if key != "revision" and not key.startswith("next")}


class Oracle:
    def __init__(self, cli, directory, suite, fixture):
        self.cli = cli
        self.directory = directory
        self.protocol = suite["protocolVersion"]
        self.prompt = suite["prompt"]
        self.fixture = fixture
        self.frozen = suite["scoring"]
        self.tolerance = self.frozen["absoluteToleranceMetres"]
        self.base_revision = int(fixture.document["revision"])
        self.source_hash = digest(fixture.source)

    def refs(self, model):
        return {row["ref"]["body"]: row["ref"]
                for row in model.items("entities.query", recursive=True, includeHidden=True)}

    def dimensions(self, data, expected, label):
        bounds = data["bounds"]
        check(bounds is not None and near(bounds["dimensions"], expected, self.tolerance),
              label)

    def draft(self, model, draft, revision):
        refs = self.refs(model)
        frozen = self.frozen
        widths = [frozen["outerWidth"], frozen["originalOuterWidth"]]
        check(all(body in refs for body in (*self.fixture.windows, self.fixture.glass,
                                           self.fixture.wall)), "missing fixture geometry")
        for body, width in zip(self.fixture.windows, widths):
            self.dimensions(self.staged_measure(model, refs[body], draft, revision),
                            [width, frozen["depth"], frozen["height"]], "staged window")
            self.dimensions(model.measure(refs[body]),
                            [frozen["originalOuterWidth"], frozen["depth"], frozen["height"]],
                            "draft leaked to live state")
        self.dimensions(self.staged_measure(model, refs[self.fixture.glass], draft, revision),
                        [frozen["clearWidth"], 0, frozen["height"] - 2 * frozen["member"]],
                        "staged clear frame")
        wall = refs[self.fixture.wall]
        before = model.measure(wall)["volume"]
        after = self.staged_measure(model, wall, draft, revision)["volume"]
        removed = (widths[0] - widths[1]) * frozen["height"] * frozen["wallThickness"]
        check(before is not None and after is not None
              and near([before - after], [removed], self.tolerance),
              "staged host opening volume")

    def staged_measure(self, model, target, draft, revision):
        try:
            return model.measure(target, staged=(draft, revision))
        except Refused as error:
            if error.code == "NOT_FOUND":
                raise Rejected("missing staged fixture geometry") from error
            raise

    def geometry(self, model, width):
        refs = self.refs(model)
        f, frozen = self.fixture, self.frozen
        right = f.right
        front_normal = (-right[1], right[0], 0)
        original = frozen["originalOuterWidth"]
        height, depth, member, sill = (frozen[key] for key in ("height", "depth", "member", "sill"))
        thickness = frozen["wallThickness"]
        for body, centre, outer in zip(f.windows, frozen["centres"], (width, original)):
            check(body in refs, "target geometry")
            measurement = model.measure(refs[body])
            self.dimensions(measurement, [outer, depth, height], "target geometry")
            world = model.measure(refs[body], "world")["bounds"]
            check(world is not None, "missing window world bounds")
            centre_world = [(a + b) / 2 for a, b in zip(world["minimum"], world["maximum"])]
            expected = [origin + x * centre + y * thickness / 2
                        for origin, x, y in zip(f.origin, right, front_normal)]
            expected[2] += sill + height / 2
            check(near(centre_world, expected, self.tolerance), "centre or sill changed")

        clear = frozen["clearWidth"] if width == frozen["outerWidth"] else width - 2 * member
        check(f.frame in refs, "missing frame")
        frame = model.measure(refs[f.frame])
        self.dimensions(frame, [width, depth, height], "outer frame")
        check(frame["solidStatus"] == "solid" and near(
            [frame["volume"]], [(width * height - clear * (height - 2 * member)) * depth],
            self.tolerance), "Frame solid volume/member thickness")
        check(f.glass in refs, "missing glass")
        glass = model.measure(refs[f.glass])
        self.dimensions(glass, [clear, 0, height - 2 * member], "clear aperture")
        check(near(glass["bounds"]["minimum"], [-clear / 2, thickness / 2, member],
                     self.tolerance), "Clear aperture must be inset on both sides")
        frame_faces = model.items("topology.query", target=refs[f.frame], kind="face",
                                  space="local")
        hole_planes = []
        for face in frame_faces:
            if face["loops"] != 2 or not near([abs(face["normal"][1])], [1], self.tolerance):
                continue
            hole = model.items("topology.face_loop", target=face["ref"], loop=1, space="local")
            plane = face["planeOrigin"][1]
            wanted = [(x, plane, z) for x in (-clear / 2, clear / 2)
                      for z in (member, height - member)]
            if self.loop_matches(hole, wanted):
                hole_planes.append(plane)
        check(near(sorted(hole_planes), [(thickness - depth) / 2, (thickness + depth) / 2],
                     self.tolerance), "Frame cutout perimeter or through-depth")

        room_width, room_depth, room_height = frozen["room"]
        check(f.wall in refs, "missing host wall")
        wall = model.measure(refs[f.wall])
        surrounding_volume = ((room_width * room_depth
                               - (room_width - 2 * thickness) * (room_depth - 2 * thickness))
                              * room_height)
        volume = surrounding_volume - height * thickness * (original + width)
        check(wall["solidStatus"] == "solid" and near([wall["volume"]], [volume],
                                                       self.tolerance), "Host solid volume")
        faces = model.items("topology.query", target=refs[f.wall], kind="face", space="local")
        material = indexed(f.document["bodies"])[f.wall]["materials"]
        check(all(face["materials"] == dict(zip(("front", "back"), material)) for face in faces),
                "An opening face changed the host finish")
        for centre, outer in zip(frozen["centres"], (width, original)):
            for edge in (centre - outer / 2, centre + outer / 2):
                self.jamb(model, faces, edge, sill, height, thickness)
        return {"outerWidth": width, "clearWidth": round(clear, 6), "wallVolume": round(volume, 6)}

    def loop_matches(self, loop, wanted):
        points = sorted(tuple(round(value, 8) for value in row["point"]) for row in loop)
        return len(points) == len(wanted) and all(
            near(a, b, self.tolerance) for a, b in zip(points, wanted))

    def jamb(self, model, faces, edge, sill, height, thickness):
        # Measure both through-wall jambs, rejecting a matching bounding box or
        # wall volume with an uncut or misplaced host opening.
        wanted = sorted((edge, y, z) for y in (0, thickness) for z in (sill, sill + height))
        for face in faces:
            if not near([face["planeOrigin"][0], abs(face["normal"][0])],
                        [edge, 1], self.tolerance):
                continue
            loop = model.items("topology.face_loop", target=face["ref"], loop=0, space="local")
            if self.loop_matches(loop, wanted):
                return
        raise Rejected(f"Missing full-depth jamb at room-frame x={edge}")

    def reopen(self, path, width, label):
        # A fresh process uses a fresh outcome store and never recovers an
        # unsaved commit when testing persistence.
        with Wire(self.cli, self.directory, "session", self.protocol, source=path,
                  outcomes=f"inspect-{label}") as wire:
            model = Model(wire.request)
            measured = self.geometry(model, width)
            document = native_model(path)
            require(model.document == document["documentId"]
                    and int(model.revision) == int(document["revision"]), "Reopen metadata")
        return document, measured

    def unchanged(self, path, label):
        document, _ = self.reopen(path, self.frozen["originalOuterWidth"], label)
        check(scene(document) == scene(self.fixture.document), f"{label} changed scene records")

    def adversarial_evidence(self, path, case):
        original, widened = (self.frozen[key] for key in ("originalOuterWidth", "outerWidth"))
        if case == "reject-save":
            self.unchanged(path, "partial")
        elif case == "reject-retry":
            self.reopen(path, widened, "retry")
        else:
            with Wire(self.cli, self.directory, "session", self.protocol, source=path,
                      outcomes="inspect-wrong-target") as wire:
                model = Model(wire.request)
                refs = self.refs(model)
                for body, width in zip(self.fixture.windows, (original, widened)):
                    self.dimensions(model.measure(refs[body]),
                                    [width, self.frozen["depth"], self.frozen["height"]],
                                    "wrong-target adversarial witness")

    def saved(self, path, commit, save, label="published"):
        revision, operations, document = self.save_evidence(path, commit, save)
        check(revision - self.base_revision == self.frozen["commitDelta"], "commit count")
        # Durable results include one recipe report per executed recipe command.
        # The revision counts publications, so it cannot detect two resizes in one draft.
        check(sum(row["recipe"] == "window-resize-v1" for row in operations) == 1,
              "resize count")

        # A new session reopens the designated file without recovering a commit.
        with Wire(self.cli, self.directory, "session", self.protocol, source=path,
                  outcomes=f"inspect-{label}") as wire:
            model = self.saved_model(wire)
            check(model.document == self.fixture.document["documentId"]
                  and model.revision == str(revision), "save evidence")
            measured = self.geometry(model, self.frozen["outerWidth"])
        self.preserved(document)
        return measured

    def saved_model(self, wire):
        try:
            return Model(wire.request)
        except (StreamClosed, BrokenPipeError) as error:
            # The CLI reads and validates the native image before replying to
            # session.describe. Preserve protocol failures and crashes.
            try:
                diagnostic = json.loads(wire.diagnostic())
            except ValueError:
                raise error from None
            if (isinstance(diagnostic, dict) and diagnostic.get("status") == "failed"
                    and diagnostic.get("code") in ("INPUT_ERROR", "INVALID_OPERATION")):
                raise Rejected("save evidence") from error
            raise

    def save_evidence(self, path, commit, save):
        expected_document = self.fixture.document["documentId"]
        check(isinstance(commit, dict) and commit.get("status") == "committed"
              and commit.get("documentId") == expected_document
              and type(commit.get("apiVersion")) is int and commit["apiVersion"] == 1
              and isinstance(save, dict) and save.get("status") == "saved"
              and save.get("documentId") == expected_document
              and type(save.get("apiVersion")) is int and save["apiVersion"] == 1,
              "save evidence")
        result = commit.get("result")
        check(isinstance(result, dict) and type(result.get("transactionApiVersion")) is int
              and result["transactionApiVersion"] == 1, "save evidence")
        revision = revision_number(result.get("revision"))
        base_revision = revision_number(commit.get("baseRevision"))
        check(revision == base_revision + 1 and save.get("revision") == str(revision),
              "save evidence")

        undo = result.get("undo")
        check(isinstance(undo, dict) and undo.get("commitRevision") == str(revision)
              and isinstance(undo.get("label"), str) and isinstance(undo.get("taskId"), str)
              and isinstance(undo.get("request"), str) and type(undo.get("assistant")) is bool,
              "save evidence")
        check(undo["request"] == self.prompt and undo["assistant"], "scoped undo record")
        operations = result.get("recipeOperations")
        check(isinstance(operations, list)
              and all(isinstance(row, dict) and isinstance(row.get("recipe"), str)
                      for row in operations), "save evidence")

        check(path.is_file(), "save evidence")
        try:
            actual_hash = digest(path)
        except OSError as error:
            raise Rejected("save evidence") from error
        check(save.get("sha256") == actual_hash, "save evidence")
        try:
            header, manifest, document = native_parts(path)
        except (OSError, AssertionError, KeyError, TypeError, ValueError, OverflowError,
                IndexError, struct.error, RecursionError) as error:
            # Translate file and native parser errors only. Transport and scoring
            # bugs surface separately from a candidate's invalid evidence.
            raise Rejected("save evidence") from error
        check(header[8:12] == b"\x02\x00\x00\x00"
              and isinstance(document, dict)
              and manifest.get("documentId") == document.get("documentId") == expected_document
              and manifest.get("revision") == document.get("revision") == str(revision),
              "save evidence")
        return revision, operations, document

    def preserved(self, after):
        before = self.fixture.document
        f = self.fixture
        special = {"bodies", "definitions", "instances"}
        check({k: v for k, v in scene(before).items() if k not in special}
                == {k: v for k, v in scene(after).items() if k not in special},
                "Unrelated document records or materials changed")
        old, new = indexed(before["bodies"]), indexed(after["bodies"])
        check(old.keys() == new.keys(), "Unexpected body allocation or removal")
        first = f.windows[0]
        wall_geometry = {"vertices", "edges", "faces", "wires", "faceMaterials",
                         "faceColors", "faceTextureMappings", "edgeAppearances",
                         "nextId", "nextEdgeId"}
        for key in old:
            a, b = old[key], new[key]
            if key == first:
                expected = {**a, "properties": {**a["properties"], "recipe.width":
                                              self.frozen["outerWidth"]}}
                check(expected == b, "Target placement or unrelated properties changed")
            elif key == f.wall:
                check({k: v for k, v in a.items() if k not in wall_geometry}
                        == {k: v for k, v in b.items() if k not in wall_geometry},
                        "Host attributes changed")
            else:
                check(a == b, f"Unrelated body changed at fixture handle {key}")
        prior_instances = indexed(before["instances"], "root")
        final_instances = indexed(after["instances"], "root")
        check(prior_instances.keys() == final_instances.keys(), "Placement membership changed")
        check(all(prior_instances[key] == final_instances[key] for key in prior_instances
                    if key != first), "Sibling or unrelated instance changed")
        prior_defs, final_defs = indexed(before["definitions"]), indexed(after["definitions"])
        unique = final_instances[first]["definition"]
        check({**prior_instances[first], "definition": unique} == final_instances[first],
              "Target instance binding changed")
        check(unique not in prior_defs and final_defs.keys() == prior_defs.keys() | {unique}
                and all(final_defs[key] == record for key, record in prior_defs.items()),
                "Resize must make only the selected instance unique")
        old_members = indexed(prior_defs[prior_instances[first]["definition"]]["members"])
        new_members = indexed(final_defs[unique]["members"])
        check(old_members.keys() == new_members.keys(), "Frame/glass definition members changed")
        for field in ("materials", "faceMaterials", "faceColors", "faceTextureMappings"):
            check(all(old_members[key][field] == new_members[key].get(field) for key in old_members),
                  f"Frame or glass {field} changed")
