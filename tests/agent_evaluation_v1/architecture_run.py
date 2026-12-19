#!/usr/bin/env python3
"""Replay the ID-free R151 task through the compact Automate file endpoint."""

import argparse
from decimal import Decimal
from hashlib import sha256
import json
from math import isclose
from pathlib import Path
from shutil import copyfile
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.append(str(Path(__file__).resolve().parents[1]))

from compact_mcp_test import PROTOCOL, check_output, client, matches
from transport import TIMEOUT, environment, require


TASK = Path(__file__).with_name("architecture_task.md")
RECIPE = TASK.parents[2] / "examples" / "architecture-revision.json"
DIVIDER = "Shared Divider"
DOOR = "Divider Door"
WINDOW = "Divider Window"
FURNITURE = ("West Bench", "Middle Cabinet", "East Chest")
SHEET = "Revision Plan"
VIEW = "Two-Room Plan"
IDENTITY = ("documentId", "epoch", "requestId", "payloadHash")
UNAVAILABLE_PDF = {"helper_missing", "helper_incompatible", "sandbox_unavailable",
                   "offscreen_unavailable", "fonts_unavailable"}
BLOCKED_EFFECTS = {"evaluation": "started", "draft": "unchanged",
              "publication": "unchanged", "outcome": "unchanged"}


def only_named(rows, name):
    exact = [row for row in rows if row["name"] == name]
    require(len(exact) == 1, f"Expected exactly one match for {name!r}, found {len(exact)}")
    return exact[0]


class ArchitectureSession:
    def __init__(self, connection, *, save=False, pdf=False):
        self.connection = connection
        server, _ = connection.rpc("server/discover")
        require(PROTOCOL in server["supportedVersions"], server)
        listing, _ = connection.rpc("tools/list")
        connection.tools = {tool["name"]: tool for tool in listing["tools"]}
        require(len(connection.tools) == len(listing["tools"]) and not listing.get("nextCursor"),
                "Compact tool list is incomplete")
        self.summary = self("model.summary")
        require(self.summary["binding"] == "file" and self.summary["profile"] == "automate"
                and self.summary["grants"] == {"inspect": True, "automate": True, "image": False,
                                               "save": save, "export": pdf}, self.summary)
        require(("model.save" in connection.tools) == save
                and ("model.export" in connection.tools) == pdf, "Unexpected artifact grants")

    def __call__(self, name, arguments=None, *, errors=()):
        arguments = arguments or {}
        entry = self.connection.tools[name]
        require(matches(entry["inputSchema"], arguments), (name, arguments))
        envelope, _ = self.connection.rpc("tools/call", name=name, arguments=arguments)
        value = envelope["structuredContent"]
        content, = envelope["content"]
        require(content["type"] == "text" and json.loads(content["text"]) == value, envelope)
        check_output(entry, value, failed=envelope["isError"])
        if envelope["isError"]:
            require(value["code"] in errors, (name, value))
        return value

    def scope(self):
        return {"documentId": self.summary["documentId"],
                "expectedRevision": self.summary["revision"]}

    def describe(self, name, kind):
        result = self("tools.describe", {"name": name})
        require(result["name"] == name and result["kind"] == kind, result)
        return result["inputSchema"]

    def inspect(self, query, arguments=None, *, staged=None):
        scope = staged if staged is not None else self.scope()
        result = self("model.inspect", {**scope, "query": query, "arguments": arguments or {}})
        revision = int(self.summary["revision"]) + (staged is not None)
        require(result["query"] == query and result["documentId"] == self.summary["documentId"]
                and result["revision"] == str(revision), result)
        return result["data"]

    def pages(self, read):
        rows, cursors = [], set()
        params = {"limit": 2}
        while True:
            page = read(params)
            rows.extend(page["items"])
            cursor = page.get("nextCursor")
            if not cursor:
                require(len(rows) == page["total"], page)
                return rows
            require(cursor not in cursors, "Repeated page cursor")
            cursors.add(cursor)
            params["cursor"] = cursor

    def target(self, name):
        def read(page):
            result = self("model.find", {**self.scope(), "text": name, **page})
            require(result["documentId"] == self.summary["documentId"]
                    and result["revision"] == self.summary["revision"], result)
            return result

        return {"targetHandle": only_named(self.pages(read), name)["targetHandle"]}

    def entity(self, name):
        # Clearance and reporting accept read references. Writes use opaque handles.
        return only_named(self.pages(lambda page: self.inspect(
            "entities.query", {"nameContains": name, **page})), name)["ref"]

    def append(self, staged, operation, inputs, schemas, *, errors=()):
        for item in inputs:
            require(matches(schemas[item["command"]], item), item)
        steps = [{"stepId": f"{operation}-{index}", "input": item}
                 for index, item in enumerate(inputs, 1)]
        return self("model.modify", {**staged, "operationId": operation, "steps": steps},
                    errors=errors)


def fixture(program, directory, option, path):
    return subprocess.run([program, option, path], cwd=directory,
                          env={**environment(directory), "QT_QPA_PLATFORM": "offscreen"},
                          capture_output=True, check=True, timeout=TIMEOUT).stdout


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def bind_recipe(value, handles):
    if isinstance(value, list):
        return [bind_recipe(item, handles) for item in value]
    if isinstance(value, dict):
        if set(value) == {"name"}:
            return handles[value["name"]]
        return {key: ("world" if key == "frame" and item == "0" else bind_recipe(item, handles))
                for key, item in value.items()}
    return value


def quantities(session, *, staged=None):
    data = session.inspect("report.run", {"request": {"metrics": ["architecture"],
                                                       "precision": "full"}}, staged=staged)
    require(data["metadata"]["metrics"] == ["architecture"]
            and data["metadata"]["units"] == {"length": "m", "area": "m2", "volume": "m3"}, data)
    return data["architecture"]


def check_quantities(architecture, refs, expected_areas):
    rooms = architecture["rooms"]
    room_ids = {row["id"] for row in rooms}
    walls = {row["name"]: row for row in architecture["walls"]}
    openings = {row["id"]: row for row in architecture["openings"]}
    require(not architecture["warnings"] and len(room_ids) == len(rooms) == 2
            and len(architecture["walls"]) == len(walls) == 5
            and len(architecture["openings"]) == len(openings) == 2, architecture)
    areas = sorted(Decimal(row["netArea"]) for row in rooms)
    require(areas == [Decimal(area) for area in expected_areas], rooms)

    divider = walls[DIVIDER]
    door_id, window_id = (refs[name]["body"] for name in (DOOR, WINDOW))
    require(divider["id"] == refs[DIVIDER]["body"] and divider["openingCount"] == 2
            and all(Decimal(row["netVolume"]) > 0 for row in walls.values()), walls)
    for room in rooms:
        require(divider["id"] in room["wallIds"] and len(room["wallIds"]) == 4
                and set(room["openingIds"]) == {door_id, window_id}, room)
    expected = {door_id: ("door", "right", "1.5", "0", "0.9", "2.1"),
                window_id: ("window", "left", "4", "0.8", "1", "1.2")}
    for body, (kind, side, *dimensions) in expected.items():
        row = openings[body]
        require(row["wall"] == divider["id"] and row["kind"] == kind and row["side"] == side
                and set(row["roomIds"]) == room_ids, row)
        require([Decimal(row[key]) for key in ("station", "sill", "width", "height")]
                == [Decimal(value) for value in dimensions], row)


def clearances(session, refs, *, staged=None):
    names = {refs[name]["body"]: name for name in FURNITURE}
    data = session.inspect("geometry.clearance", {"bodies": list(names), "pairBudget": 3},
                           staged=staged)
    require(data["space"] == "world" and data["total"] == data["pairsExamined"] == 3
            and not data.get("nextCursor") and len(data["items"]) == 3, data)
    result = {}
    for item in data["items"]:
        require(item["classification"] == "separated" and item["distance"] is not None, item)
        pair = sorted((names[item["first"]["body"]], names[item["second"]["body"]]),
                      key=FURNITURE.index)
        result[" / ".join(pair)] = item["distance"]
    return result


def check_clearances(observed, adjacent):
    expected = {"West Bench / Middle Cabinet": adjacent[0],
                "Middle Cabinet / East Chest": adjacent[1], "West Bench / East Chest": 1.75}
    require(observed.keys() == expected.keys() and all(
        isclose(observed[key], gap, rel_tol=0, abs_tol=1e-7) for key, gap in expected.items()),
        observed)


def furniture_bounds(session, refs, *, staged=None):
    return {name: session.inspect("measure.entity", {"target": refs[name], "space": "world"},
                                  staged=staged)["bounds"] for name in FURNITURE}


def check_measurement(bounds, assertion):
    measured = bounds[assertion["body"]["name"]][assertion["metric"]]
    require(len(measured) == len(assertion["expected"]) and all(
        isclose(actual, expected, rel_tol=0, abs_tol=assertion["tolerance"])
        for actual, expected in zip(measured, assertion["expected"])), measured)


def sheet_state(session):
    sheet = only_named(session.pages(lambda page: session.inspect("drawing_sheets.query", page)),
                       SHEET)
    description = session.inspect("drawing_sheet.describe", {"sheet": sheet["id"]})
    view = only_named(description["views"], VIEW)
    status = session.inspect("drawing_view.describe", {"view": view["id"]})["status"]
    return sheet["number"], status["state"]


def revise(session, recipe, prompt, output):
    names = (DIVIDER, DOOR, WINDOW, *FURNITURE)
    handles = {name: session.target(name) for name in names}
    refs = {name: session.entity(name) for name in names}
    schemas = {name: session.describe(name, "command")
               for name in ("wall.slide", "layout.distribute", "assert.measurement",
                            "wall.opening.set")}
    session.describe("geometry.clearance", "query")
    session.describe("report.run", "query")
    require([item["command"] for item in recipe] == [
        "wall.slide", "layout.distribute", "assert.measurement", "assert.clearance"], recipe)
    edits = recipe[:3]
    measurement, clearance = recipe[2:]
    require(clearance["bodies"] == [{"name": name} for name in FURNITURE]
            and clearance["minimumDistance"] == 0.375, clearance)

    base_report = quantities(session)
    check_quantities(base_report, refs, ("22.04", "33.64"))
    base_clearance = clearances(session, refs)
    check_clearances(base_clearance, (0.25, 0.5))
    base_bounds = furniture_bounds(session, refs)
    require(sheet_state(session)[1] == "current", "Source sheet view is not current")
    draft = session("model.draft_begin", {
        **session.scope(), "history": {"label": "Revise two-room plan", "taskId": "r151-architecture",
                                      "request": prompt},
    })
    require(draft["baseRevision"] == session.summary["revision"] and draft["stageVersion"] == 0,
            draft)
    staged = {"draftHandle": draft["draftHandle"], "expectedVersion": 0}
    receipt = session.append(staged, "revise", bind_recipe(edits, handles), schemas)
    require(receipt == {"status": "draft", "draftHandle": staged["draftHandle"],
                        "operationId": "revise", "stageVersion": 1, "currentVersion": 1,
                        "replayed": False}, receipt)
    staged["expectedVersion"] = 1
    expected_report = quantities(session, staged=staged)
    check_quantities(expected_report, refs, ("27.84", "27.84"))
    expected_clearance = clearances(session, refs, staged=staged)
    check_clearances(expected_clearance, (clearance["minimumDistance"],) * 2)
    expected_bounds = furniture_bounds(session, refs, staged=staged)
    check_measurement(expected_bounds, measurement)
    for name in (FURNITURE[0], FURNITURE[-1]):
        require(expected_bounds[name] == base_bounds[name], f"{name} moved")

    blocked = session.append(staged, "blocked-door", [
        {"command": "wall.opening.set", "placement": handles[DOOR], "wall": handles[DIVIDER],
         "kind": "door", "side": "right", "station": 1.5, "sill": 0, "width": 6, "height": 2.1},
    ], schemas, errors={"WALL_RULE_CLEARANCE"})
    require(blocked.get("code") == "WALL_RULE_CLEARANCE"
            and blocked["path"] == "/steps/0/input/width"
            and blocked["effects"] == BLOCKED_EFFECTS, blocked)
    require(quantities(session, staged=staged) == expected_report
            and clearances(session, refs, staged=staged) == expected_clearance
            and furniture_bounds(session, refs, staged=staged) == expected_bounds,
            "Blocked resize changed the staged revision")
    require(session("model.summary") == session.summary and quantities(session) == base_report
            and clearances(session, refs) == base_clearance
            and furniture_bounds(session, refs) == base_bounds and not output.exists(),
            "Draft changed the live model or published a file")

    sealed = session("model.preview", staged)
    require(sealed["status"] == "sealed" and sealed["draftHandle"] == staged["draftHandle"]
            and sealed["stageVersion"] == 1 and sealed["baseRevision"] == session.summary["revision"]
            and sealed["documentId"] == session.summary["documentId"]
            and sealed["epoch"] == session.summary["epoch"], sealed)
    identity = {key: sealed[key] for key in IDENTITY}
    commit = session("model.commit", identity)
    revision = str(int(session.summary["revision"]) + 1)
    require(commit["status"] == "committed" and commit["baseRevision"] == sealed["baseRevision"]
            and all(commit[key] == value for key, value in identity.items())
            and commit["result"]["revision"] == revision, commit)
    require(session("model.status", identity) == commit and not output.exists(),
            "Commit was not durable or wrote the native file before save")
    session.summary = session("model.summary")
    require(session.summary["revision"] == revision and session.summary["dirty"], session.summary)
    saved = session("model.save", session.scope())
    require(saved["status"] == "saved" and saved["documentId"] == identity["documentId"]
            and saved["revision"] == revision and not saved["dirty"]
            and saved["sha256"] == digest(output), saved)
    return {"baseReport": base_report, "report": expected_report, "clearances": expected_clearance,
            "bounds": expected_bounds, "blocked": blocked, "save": saved}


def export_sheet(session, page, path, *, required):
    request = {"format": "sheet-pdf", **session.scope(), "pageRange": page, "allowChanged": True}
    reply = session("model.export", request, errors={"RENDER_UNAVAILABLE", "RENDER_DISABLED"})
    if "code" in reply:
        require(reply["details"]["reason"] in UNAVAILABLE_PDF and not path.exists()
                and not required, reply)
        return {"status": "unavailable", "reason": reply["details"]["reason"]}
    data = path.read_bytes()
    checksum = sha256(data).hexdigest()
    require(reply["format"] == "sheet-pdf" and reply["mimeType"] == "application/pdf"
            and reply["documentId"] == request["documentId"]
            and reply["revision"] == request["expectedRevision"] and reply["pageCount"] == 1
            and reply["bytes"] == len(data) and reply["sha256"] == checksum
            and reply["artifactId"] == f"sha256:{checksum}"
            and reply["losses"].get("viewChanged") == 1 and not reply["losses"].get("itemBroken")
            and data.startswith(b"%PDF-") and data.rstrip().endswith(b"%%EOF"), reply)
    return {"status": "published", "sheet": SHEET, "page": page, "receipt": reply}


def evaluate(args, directory):
    source = directory / "source.sketchyup"
    manual = directory / "manual.sketchyup"
    output = directory / "revised.sketchyup"
    pdf = directory / "revision-plan.pdf"
    if args.source is None:
        fixture(args.fixture, directory, "--write-fixture", source)
    else:
        copyfile(args.source, source)
    fixture(args.fixture, directory, "--write-manual", manual)
    source_hash = digest(source)
    grant_pdf = args.grant_sheet_pdf or args.require_pdf
    recipe = json.loads(args.recipe.read_text(encoding="utf-8"))
    prompt = TASK.read_text(encoding="utf-8").strip()
    launch = ("--profile", "automate")
    with client(args.cli, directory, environment(directory), *launch, "--input", source,
                "--outcomes", "outcomes", "--output", output) as connection:
        evidence = revise(ArchitectureSession(connection, save=True), recipe, prompt, output)

    reopen_args = ("--grant-sheet-pdf", pdf) if grant_pdf else ()
    with client(args.cli, directory, environment(directory), *launch, "--input", output,
                "--outcomes", "reopen-outcomes", *reopen_args) as connection:
        reopened = ArchitectureSession(connection, pdf=grant_pdf)
        refs = {name: reopened.entity(name) for name in FURNITURE}
        saved = evidence["save"]
        page, state = sheet_state(reopened)
        require(reopened.summary["documentId"] == saved["documentId"]
                and reopened.summary["revision"] == saved["revision"] and not reopened.summary["dirty"]
                and quantities(reopened) == evidence["report"]
                and clearances(reopened, refs) == evidence["clearances"]
                and furniture_bounds(reopened, refs) == evidence["bounds"]
                and state == "stale", "Reopened revision differs from the verified draft")
        evidence["pdf"] = (export_sheet(reopened, page, pdf, required=args.require_pdf)
                           if grant_pdf else {"status": "not_requested"})
        require(reopened("model.summary") == reopened.summary, "Sheet export changed the document")

    fixture(args.fixture, directory, "--verify", output)
    expected = json.loads(fixture(args.fixture, directory, "--normalize", manual))
    observed = json.loads(fixture(args.fixture, directory, "--normalize", output))
    require(observed == expected, {"manual": expected, "compact": observed})
    for row in evidence["report"]["walls"]:
        wall = observed["walls"][row["name"]]
        require(all(Decimal(row[key]) == Decimal(str(wall[key]))
                    for key in ("axisLength", "netVolume"))
                and row["openingCount"] == wall["openingCount"], (row, wall))
    require(digest(source) == source_hash and digest(output) == evidence["save"]["sha256"],
            "Verification or export modified a native file")
    evidence.update(task="r151-architecture", result="passed", nativeEquivalent=True,
                    sourceSha256=source_hash, native=observed)
    return evidence


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--source", type=Path,
                        help="Use a private copy of the supplied starting plan instead of generating one")
    parser.add_argument("--recipe", type=Path, default=RECIPE)
    parser.add_argument("--grant-sheet-pdf", action="store_true", help="Attempt a bound sheet export")
    parser.add_argument("--require-pdf", action="store_true", help="Grant export and require a PDF")
    args = parser.parse_args()
    args.cli = args.cli.resolve(strict=True)
    args.fixture = args.fixture.resolve(strict=True)
    try:
        with tempfile.TemporaryDirectory(prefix="sketchyup-r151-") as temporary:
            print(json.dumps(evaluate(args, Path(temporary)), sort_keys=True))
    except subprocess.CalledProcessError as error:
        sys.stderr.write(error.stderr.decode(errors="replace"))
        raise


if __name__ == "__main__":
    main()
