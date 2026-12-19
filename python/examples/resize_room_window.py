#!/usr/bin/env python3
"""Resize one window in a saved two-window SketchyUp room and verify the copy."""

import argparse
import json
import math
import os
from pathlib import Path

from sketchyup_client import Client, ClientError, Identity, step, step_output, target_ref


TOLERANCE = 1e-6


def window(client, revision, name):
    matches = [
        item
        for page in client.find_pages(
            expected_revision=revision, text=name, limit=1,
            filters={"role": "window", "kind": "component"},
            bounds={"minimum": [-100, -100, -100], "maximum": [100, 100, 100]},
            frame={"space": "world"},
        )
        for item in page["items"] if item["name"] == name
    ]
    if len(matches) != 1:
        raise RuntimeError(f"Expected one authored window named {name!r}, found {len(matches)}")
    return matches[0]


def dimensions(target):
    bounds = target["bounds"]
    return [high - low for low, high in zip(bounds["minimum"], bounds["maximum"])]


def check_width(target, expected):
    actual = dimensions(target)[0]
    if not math.isclose(actual, expected, rel_tol=0, abs_tol=TOLERANCE):
        raise RuntimeError(f"{target['name']} measures {actual} m, expected {expected} m")


def write_identity(path, identity):
    # Persist the pair before sending a commit whose reply could be lost.
    with path.open("x", encoding="utf-8") as file:
        json.dump(identity.to_wire(), file)
        file.write("\n")
        file.flush()
        os.fsync(file.fileno())
    directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def stage_resize(client, revision, selected, sibling):
    check_width(selected, 1.2)
    check_width(sibling, 1.2)
    wanted_size = dimensions(selected)
    wanted_minimum = list(selected["bounds"]["minimum"])
    wanted_minimum[0] -= (1.4 - wanted_size[0]) / 2
    wanted_size[0] = 1.4
    body = target_ref(selected)
    resized = step_output("resize", "body")
    other = target_ref(sibling)
    draft = client.begin(revision, history={"label": f"Widen {selected['name']} to 1.4 m"})
    steps = [step("resize", "assembly.window.resize", body=body, width=1.4, scope="instance")]
    for step_id, target, metric, value in (
        ("frame-size", resized, "dimensions", wanted_size),
        ("frame-position", resized, "minimum", wanted_minimum),
        ("sibling-size", other, "dimensions", dimensions(sibling)),
        ("sibling-position", other, "minimum", sibling["bounds"]["minimum"]),
    ):
        steps.append(step(step_id, "assert.measurement", body=target, space="world",
                          metric=metric, expected=value, tolerance=TOLERANCE))
    applied = draft.append("modify", steps, expected_version=draft.stage_version,
                           operation_id="resize-and-check")
    return draft.seal(applied["currentVersion"])


def require_separate_paths(paths):
    for index, path in enumerate(paths):
        for previous in paths[:index]:
            if path.resolve() == previous.resolve() or (
                path.exists() and previous.exists() and path.samefile(previous)
            ):
                raise ValueError("The input, output and identity must be separate files")


def run(args):
    require_separate_paths([args.input, args.output, args.identity])
    if args.window == args.sibling:
        raise ValueError("Select two differently named windows")
    if args.recover_latest:
        identity = Identity.from_wire(json.loads(args.identity.read_text(encoding="utf-8")))
    elif os.path.lexists(args.identity):
        raise FileExistsError(f"{args.identity} already exists; use --recover-latest to check it")

    source = args.input.read_bytes()
    with Client(args.input, cli=args.cli, profile="automate", outcomes=args.outcomes,
                output=args.output, recover_latest=args.recover_latest) as client:
        revision = client.summary()["revision"]
        if args.recover_latest:
            outcome = client.status(identity)
            if outcome["status"] in ("unknown", "pending"):
                outcome = client.reconcile(identity)
        else:
            selected = window(client, revision, args.window)
            sibling = window(client, revision, args.sibling)
            identity = stage_resize(client, revision, selected, sibling)
            write_identity(args.identity, identity)
            outcome = client.commit(identity)
        if outcome["status"] != "committed":
            raise RuntimeError(f"Request {identity.request_id} is {outcome['status']}: "
                               f"{outcome.get('result', {})}")
        revision = outcome["result"]["revision"]
        saved = client.save(revision)
        if saved.get("status") != "saved" or saved.get("revision") != revision:
            raise RuntimeError(f"Save was unconfirmed: {saved}")

    with Client(args.output, cli=args.cli) as reopened:
        state = reopened.summary()
        if state["documentId"] != identity.document_id or state["revision"] != revision:
            raise RuntimeError("The reopened copy has an unexpected document identity or revision")
        check_width(window(reopened, revision, args.window), 1.4)
        check_width(window(reopened, revision, args.sibling), 1.2)

    if args.input.read_bytes() != source:
        raise RuntimeError("The input file changed during the workflow")
    print(f"Saved and verified {args.output}: {args.window} 1.4 m, {args.sibling} 1.2 m")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", default="sketchyup-cli")
    parser.add_argument("--input", type=Path, required=True, help="Original room file")
    parser.add_argument("--output", type=Path, required=True, help="Separate native output copy")
    parser.add_argument("--outcomes", type=Path, required=True, help="Bound outcome directory")
    parser.add_argument("--identity", type=Path, required=True, help="File for the sealed identity")
    parser.add_argument("--window", default="Window A", help="Authored window to widen")
    parser.add_argument("--sibling", default="Window B", help="Authored window to preserve")
    parser.add_argument("--recover-latest", action="store_true",
                        help="Reopen the original input and store using the saved identity")
    try:
        run(parser.parse_args())
    except (ClientError, KeyError, OSError, RuntimeError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
