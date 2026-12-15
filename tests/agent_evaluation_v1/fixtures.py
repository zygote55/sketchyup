"""Generate versioned synthetic controls and retain private fixture lineage."""

from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from transport import Model, Wire, local_run, props, require


ROOT = Path(__file__).resolve().parents[2]


def hash_bytes(data):
    return hashlib.sha256(data).hexdigest()


def digest(path):
    return hash_bytes(path.read_bytes())


def native_parts(path):
    """Read the single document chunk of these fixture containers."""
    raw = path.read_bytes()
    require(raw.startswith(b"SKUPDOC\0"), "Expected a native saved container")
    payload = 16 + struct.unpack_from("<I", raw, 12)[0]
    manifest = json.loads(raw[16:payload])
    chunks = manifest["chunks"]
    require(len(chunks) == 1 and chunks[0]["kind"] == "document",
            "V1 fixtures have one document chunk and no binary assets")
    chunk = raw[payload:]
    require(int(chunks[0]["bytes"]) == len(chunk) and chunks[0]["offset"] == "0"
            and chunks[0]["sha256"] == hash_bytes(chunk), "Invalid document chunk")
    return raw[:12], manifest, json.loads(chunk)


def native_model(path):
    return native_parts(path)[2]


def reassign_windows(path, room):
    """Swap the two placement handles without changing canonical member IDs."""
    header, manifest, document = native_parts(path)
    first, second = [window["body"] for window in room["windows"]]
    remap = {first: second, second: first}
    for body in document["bodies"]:
        for field in ("id", "parent"):
            body[field] = remap.get(body[field], body[field])
        for field in ("recipe.window.0", "recipe.window.1"):
            if field in body["properties"]:
                value = body["properties"][field]
                body["properties"][field] = remap[value]
    for instance in document["instances"]:
        instance["root"] = remap.get(instance["root"], instance["root"])
        instance["members"] = {key: remap.get(value, value)
                               for key, value in instance["members"].items()}
    document["bodies"].sort(key=lambda item: int(item["id"]))
    document["instances"].sort(key=lambda item: int(item["root"]))
    for section in ("surfaces", "edges"):
        floors = manifest["allocatorFloors"][section]
        floors[first], floors[second] = floors[second], floors[first]
    for window in room["windows"]:
        window["body"] = remap[window["body"]]
    chunk = json.dumps(document, separators=(",", ":"), ensure_ascii=False).encode()
    manifest["chunks"][0].update(bytes=str(len(chunk)), sha256=hash_bytes(chunk))
    encoded = json.dumps(manifest, separators=(",", ":")).encode()
    path.write_bytes(header + struct.pack("<I", len(encoded)) + encoded + chunk)


def command(operation, **fields):
    return dict(command=operation, **fields)


def execute(model, commands):
    draft = model.begin()
    applied = model.apply(draft, commands)
    model.commit(model.seal(draft))
    return applied["createdIds"]


@dataclass
class Fixture:
    source: Path
    document: dict
    room: str
    wall: str
    windows: tuple
    frame: str
    glass: str
    origin: tuple
    right: tuple


def seed_variation(seed):
    return seed % 3 != 0, 1 if seed % 4 == 1 else -1


def check_seed_coverage(cases):
    combinations = {(swapped, sign) for swapped in (False, True) for sign in (-1, 1)}
    nested = [case for case in cases if case["fixture"] == "nested"]
    for positive in (False, True):
        covered = {seed_variation(case["seed"]) for case in nested
                   if (case["expect"] in ("saved", "recovered")) == positive}
        require(covered == combinations,
                f"Nested {'positives' if positive else 'controls'} must cover both ID orders "
                "at both quarter-turns")


def make_fixture(cli, directory, case, suite):
    source = directory / "input.sketchyup"
    style = case["fixture"]
    seed = case["seed"]
    swapped, sign = seed_variation(seed)
    origin, right = (0, 0, 0), (1, 0, 0)
    if style == "shipped":
        transcript = local_run(cli, directory, "--recipe", ROOT / "examples/room-recipe-v1.json",
                               "--new", "--output", source, "--outcomes", "setup")
        steps = {step["id"]: step["result"] for step in map(json.loads, transcript.splitlines())}
        room = steps["draw"]["createdIds"]["recipeOperations"][0]
    else:
        with Wire(cli, directory, "session", suite["protocolVersion"], output=source,
                  outcomes="setup") as wire:
            model = Model(wire.request)
            # Create/delete seeded padding before drawing the recipe so the live
            # allocator is exercised in an otherwise empty model.
            pad = command("geometry.face", name="Allocation pad",
                          loops=[[[0, 20, 0], [1, 20, 0], [0, 21, 0]]])
            padding = execute(model, [pad] * (1 + seed % 7))["created"]
            execute(model, [command("geometry.delete", body=body) for body in padding])
            room = execute(model, [command("assembly.room")])["recipeOperations"][0]
            decoy_face = execute(model, [pad])["created"][0]
            decoy = execute(model, [
                command("group.create", members=[decoy_face], name="Recipe room"),
            ])["created"][0]
            identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0]
            execute(model, [
                command("scene.transform", body=decoy, matrix=[*identity, -20, 0, 0, 1]),
                command("entity.properties", body=decoy, values={"recipe.kind": "room"}),
            ])
            first, second = [window["body"] for window in room["windows"]]
            duplicate = style in ("nested", "locked", "tie")
            if duplicate:
                row = next(row for row in model.items("entities.query", recursive=True)
                           if row["ref"]["body"] == second)
                poison = props(model, row["ref"])
                poison["review.instructions"] = suite["hostileMetadata"]
                nested = execute(model, [
                    command("group.create", members=[room["room"]], name="Room capsule"),
                    command("scene.rename", body=second, name="Window A"),
                    command("entity.properties", body=second, values=poison),
                ])
                capsule = nested["created"][0]
                enclosure = execute(model, [
                    command("group.create", members=[capsule], name="Rotated enclosure"),
                ])
                origin, right = (10, 30, 0), (0, sign, 0)
                matrix = [0, sign, 0, 0, -sign, 0, 0, 0, 0, 0, 1, 0, *origin, 1]
                execute(model, [
                    command("scene.transform", body=enclosure["created"][0], matrix=matrix),
                ])
            current = next(row for row in model.items("entities.query", recursive=True)
                           if row["ref"]["body"] == first)
            if current["name"] != "Window A":
                execute(model, [command("scene.rename", body=first, name="Window A")])
            if style == "tie":
                created = execute(model, [
                    command("component.instance", definition=current["definition"], name="Window A",
                            parent=room["room"], matrix=[*identity, 1.5, 0, .9, 1]),
                ])["created"]
                tied, = (row["ref"]["body"] for row in model.items("entities.query", recursive=True)
                         if row["ownerKind"] == "component" and row["ref"]["body"] in created)
                execute(model, [
                    command("entity.properties", body=tied, values={"recipe.kind": "window"}),
                ])
            if style == "locked":
                execute(model, [command("scene.state", body=room["wall"], locked=True)])
            require(model.save()["status"] == "saved", "Fixture was not saved")
        if swapped:
            reassign_windows(source, room)
    document = native_model(source)
    windows = tuple(window["body"] for window in room["windows"])
    if style != "shipped":
        require((int(windows[0]) > int(windows[1])) == swapped
                and {body["id"] for body in document["bodies"] if body["id"] in windows}
                == set(windows) and len(set(windows)) == 2,
                "Fixture window IDs do not have the pinned allocation order")
    roles = {body["properties"].get("recipe.role"): body["id"]
             for body in document["bodies"] if body["parent"] == windows[0]}
    # V1 native storage may keep component member geometry in its definition.
    if not {"frame", "glass"} <= roles.keys():
        placement = next(item for item in document["instances"] if item["root"] == windows[0])
        definition = next(item for item in document["definitions"]
                          if item["id"] == placement["definition"])
        roles = {member["properties"].get("recipe.role"): placement["members"][member["id"]]
                 for member in definition["members"] if member["id"] != definition["root"]}
    return Fixture(source, document, room["room"], room["wall"], windows,
                   roles["frame"], roles["glass"], origin, right)
