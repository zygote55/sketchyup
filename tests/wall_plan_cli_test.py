"""Verify that separate CLI sessions can edit and inspect the same connected plan."""
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


def run(*args, reject=False):
    result = subprocess.run(args, capture_output=True, text=True, timeout=30)
    if reject:
        assert result.returncode > 0, result
    elif result.returncode:
        raise RuntimeError(f"{args!r} failed: {result.stderr}")
    return result.stdout


def inspect(cli, model, query):
    return json.loads(run(cli, "--inspect", query, "--input", model))["data"]


def check_plan(cli, model, *, moved, mixed):
    graph = inspect(cli, model, "document.describe")["wallGraph"]
    assert graph["wallCount"] == 5 and graph["nodeCount"] == 6
    assert graph["openingCount"] == (2 if mixed else 0)
    assert not graph["diagnostics"] and graph["areaUnits"] == "m2"
    rooms = graph["rooms"]
    assert len(rooms) == 2
    by_side = {}
    for room in rooms:
        [divider] = [span for span in room["boundary"] if span["wall"] == "5"]
        xy = room["footprint"]
        area = sum(x * v - y * u for (x, y), (u, v) in zip(xy, xy[1:] + xy[:1])) / 2
        assert len(xy) == 4 and math.isclose(area, room["netArea"])
        side = divider["side"]
        assert math.isclose(area, 27.84 if moved else {"left": 22.04, "right": 33.64}[side])
        by_side[side] = room["id"], room["name"], divider["fromNode"], divider["toNode"]
    assert by_side["left"][2:] == by_side["right"][2:][::-1]
    assert by_side["left"][0] != by_side["right"][0]
    items = inspect(cli, model, "entities.query")["items"]
    walls = {i["ref"]["body"]: i["wall"] for i in items if "wall" in i}
    assert len(walls) == 5
    for end, carrier, station in (("start", "1", 4), ("end", "3", 6)):
        node = walls["5"][end]
        assert node["kind"] == "tee" and node["carrier"] == carrier
        assert node["station"] == (5 if moved else station)
    openings = {i["ref"]["body"]: i["wallOpening"] for i in items if "wallOpening" in i}
    if mixed:
        assert {o["kind"] for o in openings.values()} == {"door", "window"}
        assert all(o["wall"] == "5" for o in openings.values())
    else:
        assert not openings
    return by_side, openings


def exercise(cli, writer, root, mixed):
    examples = Path(__file__).resolve().parents[1] / "examples"
    initial, edited = root / "initial.sketchyup", root / "edited.sketchyup"
    if mixed:
        run(writer, "--write-example", initial)
    else:
        run(cli, "--script", examples / "wall-plan.json", "--output", initial)
    original = initial.read_bytes()
    identity, expected = check_plan(cli, initial, moved=False, mixed=mixed)
    commands = json.loads((examples / "wall-slide.json").read_text())
    if mixed:
        [(door, binding)] = [(key, o) for key, o in expected.items() if o["kind"] == "door"]
        assert binding["width"] == .9
        binding.update(width=1.2, height=2.2)
        commands.append(dict(binding, command="wall.opening.set", placement=door))
    script = root / "edit.json"
    script.write_text(json.dumps(commands))
    run(cli, "--input", initial, "--script", script, "--output", edited)
    assert check_plan(cli, edited, moved=True, mixed=mixed) == (identity, expected)
    commands.append({"command": "wall.slide", "wall": "5", "distance": -10})
    script.write_text(json.dumps(commands))
    rejected = root / "rejected.sketchyup"
    run(cli, "--input", initial, "--script", script, "--output", rejected, reject=True)
    assert not rejected.exists() and initial.read_bytes() == original


if __name__ == "__main__":
    for use_openings in (False, True):
        with tempfile.TemporaryDirectory() as folder:
            exercise(sys.argv[1], sys.argv[2], Path(folder), use_openings)
