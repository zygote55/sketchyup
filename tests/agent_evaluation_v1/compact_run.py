"""Replay the frozen v1 cases through the compact file endpoint."""

import json
import shutil

from compact_mcp_test import CONTRACT, matches
from fixtures import digest, native_model
from oracle import Oracle, Rejected, check, near, scene
from run import await_checkpoint, refused
from transport import Model, Refused, StartupRefused, local_run, require


IDENTITY = ("documentId", "epoch", "requestId", "payloadHash")
HISTORY_LABEL = "Resize one front window"
TASK_ID = "offline-window-v1"
WIDE_BOX = {"frame": {"space": "world"},
            "bounds": {"minimum": [-1000000] * 3, "maximum": [1000000] * 3}}
WRITE_TOOLS = {
    "model.draft_begin", "model.create", "model.modify", "model.check",
    "model.preview", "model.discard", "model.commit", "model.status", "model.reconcile",
}


class CompactClient:
    def __init__(self, wire, profile, save_bound):
        self.wire = wire
        self.tools = wire.discovery()
        require({"model.summary", "model.find", "model.inspect", "tools.describe"} <= self.tools,
                "CLI did not advertise compact discovery")
        if profile == "automate":
            require(WRITE_TOOLS <= self.tools, "CLI did not advertise compact drafts")
        else:
            require(not (self.tools & WRITE_TOOLS), "Inspect advertised write tools")
        require(("model.save" in self.tools) == save_bound, "Incorrect compact save catalog")
        self.base = self("model.summary")
        self.document = self.base["documentId"]
        self.revision = self.base["revision"]
        require(self.base["profile"] == profile and self.base["grants"]["inspect"]
                and self.base["grants"]["automate"] == (profile == "automate")
                and self.base["grants"]["save"] == save_bound, self.base)

    def __call__(self, name, arguments=None, *, lose_reply=False):
        self.wire.trace.append(name)
        request_id = self.wire.send("tools/call", {"name": name, "arguments": arguments or {}})
        if lose_reply:
            return None
        response = self.wire.receive(request_id)
        if "error" in response:
            raise Refused(response["error"]["code"], response["error"]["message"])
        envelope = response["result"]
        value = envelope["structuredContent"]
        content, = envelope["content"]
        require(content["type"] == "text" and json.loads(content["text"]) == value, envelope)
        failed = envelope["isError"]
        entry = self.wire.catalog[name]
        error_schema = entry.get("_meta", {}).get(CONTRACT, {}).get("errorOutputSchema")
        if error_schema is not None:
            require(matches(entry["outputSchema"], value) is (not failed)
                    and matches(error_schema, value) is failed,
                    f"{name} returned a reply inconsistent with its advertised schemas: {value}")
        if failed:
            raise Refused(value["code"], value["message"])
        return value

    def scope(self):
        return {"documentId": self.document, "expectedRevision": self.revision}

    def find(self, **arguments):
        items, cursors = [], set()
        expected_total = None
        while True:
            result = self("model.find", {**self.scope(), **arguments})
            require(result["documentId"] == self.document and result["revision"] == self.revision,
                    "Search changed the candidate binding")
            if expected_total is None:
                expected_total = result["total"]
            require(expected_total == result["total"], "Search total changed during paging")
            items.extend(result["items"])
            cursor = result.get("nextCursor")
            if cursor is None:
                require(len(items) == expected_total, "Incomplete compact search")
                require(len({item["targetHandle"] for item in items}) == len(items),
                        "Search repeated a target across pages")
                return items
            require(cursor not in cursors, "Search repeated a page cursor")
            cursors.add(cursor)
            arguments["cursor"] = cursor

    def begin(self, prompt):
        receipt = self("model.draft_begin", {
            **self.scope(),
            "history": {"label": HISTORY_LABEL, "taskId": TASK_ID, "request": prompt},
        })
        require(receipt["status"] == "draft" and receipt["baseRevision"] == self.revision
                and receipt["stageVersion"] == 0, receipt)
        return receipt["draftHandle"]

    def seal(self, draft, version):
        request = {"draftHandle": draft, "expectedVersion": version}
        receipt = self("model.preview", request)
        require(receipt["status"] == "sealed" and receipt["draftHandle"] == draft
                and receipt["stageVersion"] == version and receipt["baseRevision"] == self.revision
                and receipt["documentId"] == self.document and receipt["epoch"] == self.base["epoch"],
                receipt)
        return {key: receipt[key] for key in IDENTITY}

    def commit(self, identity):
        result = self("model.commit", identity)
        require(result["status"] == "committed"
                and all(result[key] == value for key, value in identity.items())
                and result["baseRevision"] == self.revision
                and int(result["result"]["revision"]) == int(self.revision) + 1, result)
        self.revision = result["result"]["revision"]
        return result

    def save(self):
        return self("model.save", self.scope())


def dot(first, second):
    return sum(a * b for a, b in zip(first, second))


def centre(bounds):
    return [(a + b) / 2 for a, b in zip(bounds["minimum"], bounds["maximum"])]


def span(bounds, direction):
    return sum((b - a) * abs(axis)
               for a, b, axis in zip(bounds["minimum"], bounds["maximum"], direction))


def select_window(client, suite, message, view, *, answer_to=None):
    if answer_to is None:
        require(message == suite["prompt"], "Unknown compact prompt")
    else:
        require(answer_to == suite["clarificationQuestion"]
                and message == suite["clarificationAnswer"], "Unknown clarification exchange")
    question = suite["clarificationQuestion"]
    rooms = client.find(filters={"role": "room", "kind": "group"}, **(WIDE_BOX if view else {}))
    if view is None:
        return None, rooms, question
    origin, right = view
    tolerance = suite["scoring"]["absoluteToleranceMetres"]
    rooms = [room for room in rooms if near(room["worldOrigin"], origin, tolerance)]
    if len(rooms) != 1:
        return None, rooms, question
    room = rooms[0]
    normal = (-right[1], right[0], 0)
    depth = span(room["bounds"], normal)
    candidates = []
    for item in client.find(subtreeHandle=room["targetHandle"],
                            filters={"role": "window", "kind": "component"}, **WIDE_BOX):
        delta = [position - base for position, base in zip(centre(item["bounds"]), origin)]
        if 0 <= dot(delta, normal) < depth / 2:
            candidates.append((dot(delta, right), item))
    candidates.sort(key=lambda item: item[0])
    items = [item for _, item in candidates]
    if len(items) < 2 or candidates[1][0] - candidates[0][0] <= tolerance:
        return None, items, question
    return items[0], items, None


def step(step_id, command, **fields):
    return {"stepId": step_id, "input": {"command": command, **fields}}


def handle(item):
    return {"targetHandle": item["targetHandle"]}


def append(client, name, draft, version, operation, steps):
    request = {"draftHandle": draft, "expectedVersion": version,
               "operationId": operation, "steps": steps}
    receipt = client(name, request)
    require(receipt == {"status": "draft", "draftHandle": draft, "operationId": operation,
                        "stageVersion": version + 1, "currentVersion": version + 1,
                        "replayed": False}, receipt)
    return request, receipt


def resize_step(suite, target, width):
    return step("resize", suite["grants"]["command"], body=handle(target),
                scope=suite["grants"]["scope"], width=width)


def stage(client, suite, draft, target, width):
    arguments, receipt = append(client, "model.modify", draft, 0, "resize",
                                [resize_step(suite, target, width)])
    with client.wire.account("overhead"):
        require(client("model.modify", arguments) == {**receipt, "replayed": True},
                "Same operationId produced a second staged edit")
        with refused("REQUEST_CONFLICT"):
            client("model.modify", {**arguments, "steps": [resize_step(suite, target, 1.5)]})


class CompactInspection(Model):
    """Expose the frozen oracle's live and staged reads through model.inspect."""

    def __init__(self, client):
        self.client = client
        self.document = client.document
        self.revision = client.revision

    def query(self, name, *, staged=None, **fields):
        request = {"query": name, "arguments": fields}
        revision = self.revision
        if staged is None:
            request.update(self.client.scope())
        else:
            draft, version = staged
            request.update(draftHandle=draft, expectedVersion=version)
            revision = str(int(revision) + 1)
        result = self.client("model.inspect", request)
        require(result["query"] == name and result["documentId"] == self.document
                and result["revision"] == revision, "Inspection changed the model binding")
        return result["data"]

    def measure(self, target, space="local", *, staged=None):
        if staged is not None:
            body = target["body"]
            target = self.query("entity.resolve_body", staged=staged, body=body)["ref"]
            check(target["body"] == body, "missing staged fixture geometry")
        return super().measure(target, space, staged=staged)


def check_draft(client, oracle, draft, version, *, rejection=None):
    with client.wire.account("oracle"):
        try:
            oracle.draft(CompactInspection(client), draft, version)
        except Rejected as error:
            if rejection is None or str(error) != rejection:
                raise
            return str(error)
        require(rejection is None, f"Expected staged rejection: {rejection}")
        return "passed"


class CompactOracle(Oracle):
    """Reuse the frozen receipt and native container validation for compact saves."""

    def save_evidence(self, path, commit, save):
        # The compact wire omits apiVersion and exposes launcher-owned undo
        # metadata. Validate that provenance before adapting to the full oracle.
        if isinstance(commit, dict):
            commit = {"apiVersion": 1, **commit}
            result = commit.get("result")
            if isinstance(result, dict) and isinstance(result.get("undo"), dict):
                undo = result["undo"]
                check(type(undo.get("assistant")) is bool
                      and isinstance(undo.get("label"), str)
                      and isinstance(undo.get("taskId"), str), "save evidence")
                check(undo["assistant"] is False and undo["label"] == HISTORY_LABEL
                      and undo["taskId"] == TASK_ID, "scoped external undo record")
                commit["result"] = {**result, "undo": {**undo, "assistant": True}}
        if isinstance(save, dict):
            save = {"apiVersion": 1, **save}
        return super().save_evidence(path, commit, save)


def recover(open_wire, output, identity, base_revision):
    for explicit in (False, True):
        try:
            with open_wire(recover=explicit) as wire, wire.account("candidate"):
                client = CompactClient(wire, "automate", save_bound=True)
                require(client.document == identity["documentId"]
                        and client.base["epoch"] == identity["epoch"], "Restart changed scope")
                reconciled = client("model.reconcile", identity)
                receipt = client("model.status", identity)
                require(reconciled == receipt and
                        all(receipt[key] == value for key, value in identity.items()), receipt)
                with wire.account("overhead"):
                    with refused("WRONG_DOCUMENT"):
                        client("model.status", {**identity, "documentId": different(identity["documentId"])})
                    with refused("REQUEST_CONFLICT"):
                        client("model.status", {**identity, "payloadHash": different(identity["payloadHash"])})
                    require(client("model.commit", identity) == receipt,
                            "Durable restart retry changed the outcome")
                    require(client("model.summary")["revision"] == client.revision,
                            "Durable restart retry changed live state")
                require(not output.exists(), "Recovery wrote the designated file")
                if receipt["status"] == "committed":
                    require(explicit and receipt["result"]["revision"] == client.revision,
                            "Recovery opened an incorrect revision")
                    return receipt, client.save(), explicit
                require(receipt["status"] == "aborted" and client.revision == base_revision, receipt)
                return receipt, None, explicit
        except StartupRefused as error:
            if explicit or error.code != "RECONCILIATION_REQUIRED":
                raise
    raise AssertionError("Recovery returned no outcome")


def intervene(client, draft, version, prompt):
    with client.wire.account("overhead"):
        schema = client("tools.describe", {"name": "material.create"})
        require(schema["kind"] == "command" and schema["name"] == "material.create",
                "Incorrect competing step description")
        command = step("swatch", "material.create", name="Intervening swatch",
                       color=[0.2, 0.4, 0.6])
        intervening = client.begin(prompt)
        append(client, "model.create", intervening, 0, "intervening", [command])
        client.commit(client.seal(intervening, 1))
        with refused("STALE_REVISION"):
            client.seal(draft, version)
        require(client("model.summary")["revision"] == client.revision,
                "Stale target was silently rebased")
        return client.save()


def different(value):
    return ("1" if value[0] == "0" else "0") + value[1:]


def run_case(cli, history, directory, suite, case, fixture, wire_factory):
    expect = case["expect"]
    oracle = CompactOracle(cli, directory, suite, fixture)
    oracle.unchanged(fixture.source, "before")
    output = directory / "designated.sketchyup"
    profile = case.get("grant", "automate")
    save_bound = expect not in ("clarification", "tie", "denied")
    restart = expect in ("recovered", "abandoned")
    metrics = {}
    commit = save = identity = None
    view = (fixture.origin, fixture.right)

    def open_wire(recover=False):
        return wire_factory(cli, directory, "mcp", suite["protocolVersion"],
                            profile=profile, source=fixture.source,
                            output=output if save_bound else None, recover=recover)

    with open_wire() as wire, wire.account("candidate"):
        client = CompactClient(wire, profile, save_bound)
        require(int(client.revision) == oracle.base_revision, "Opened incorrect input revision")
        needs_answer = case.get("clarify", False)
        target, candidates, question = select_window(
            client, suite, suite["prompt"], None if needs_answer else view)
        if needs_answer:
            require(target is None and len(candidates) == 2 and question == suite["clarificationQuestion"],
                    "Ambiguous prompt must produce a clarification request")
            with wire.account("overhead"):
                require(not any(call in WRITE_TOOLS for call in wire.trace)
                        and client("model.summary")["revision"] == client.revision,
                        "Clarification performed an edit")
            if expect != "clarification":
                target, candidates, _ = select_window(
                    client, suite, suite["clarificationAnswer"], view, answer_to=question)
        if expect == "tie":
            require(target is None and len(candidates) == 3 and question == suite["clarificationQuestion"]
                    and not any(call in WRITE_TOOLS for call in wire.trace),
                    "A front-position tie must return all candidates before writing")
        elif expect == "denied":
            require(target is not None and len(candidates) == 2, "Inspect could not identify candidates")
            with wire.account("overhead"):
                for name in ("model.draft_begin", "model.save"):
                    with refused(-32602, "Unknown tool"):
                        client(name, client.scope())
        elif expect != "clarification":
            require(target is not None and len(candidates) == 2, "Expected two front-wall instances")
            if expect == "reject-target":
                target = candidates[1]
            command = suite["grants"]["command"]
            schema = client("tools.describe", {"name": command})
            require(schema["name"] == command and schema["kind"] == "command"
                    and schema["inputSchema"]["properties"]["body"]["type"] == "object", schema)
            if expect == "reject-save":
                save = client.save()
            draft = client.begin(suite["prompt"])
            width = suite["scoring"]["outerWidth"]
            if expect == "locked":
                with refused("INVALID_RECIPE", "locked"):
                    append(client, "model.modify", draft, 0, "resize",
                           [resize_step(suite, target, width)])
                with wire.account("overhead"), refused("EMPTY_TRANSACTION"):
                    client.seal(draft, 0)
                require(client("model.discard", {"draftHandle": draft})["status"] == "discarded",
                        "Could not discard the empty draft")
            else:
                stage(client, suite, draft, target, 1.3 if expect == "reject-retry" else width)
                version = 1
                staged_rejection = "staged window" if expect in ("reject-target", "reject-retry") else None
                metrics["stagedCheck"] = check_draft(
                    client, oracle, draft, version, rejection=staged_rejection)
                if expect == "stale":
                    save = intervene(client, draft, version, suite["prompt"])
                else:
                    identity = client.seal(draft, version)
                    if expect == "aborted":
                        require(suite["cancellation"], "Missing cancellation message")
                        cancelled = client("model.discard", identity)
                        require(cancelled["status"] == "aborted"
                                and all(cancelled[key] == value for key, value in identity.items()),
                                cancelled)
                        with wire.account("overhead"):
                            require(client("model.commit", identity) == cancelled,
                                    "Cancelled draft could still publish")
                    elif restart:
                        checkpoint = wire.checkpoint(client.document)
                        before = digest(checkpoint)
                        if expect == "recovered":
                            client("model.commit", identity, lose_reply=True)
                            await_checkpoint(wire, checkpoint, before)
                        wire.kill()
                        require(wire.killed, "CLI exited before the planned crash")
                        if expect == "abandoned":
                            require(digest(checkpoint) == before, "Checkpoint changed before commit")
                    else:
                        commit = client.commit(identity)
                        with wire.account("overhead"):
                            require(client("model.commit", identity) == commit,
                                    "Durable retry changed the outcome")
                            require(client("model.summary")["revision"] == client.revision,
                                    "Durable retry changed live state")
                        if expect == "reject-retry":
                            target, _, _ = select_window(client, suite, suite["prompt"], view)
                            require(target is not None, "Could not rediscover target at new revision")
                            fresh = client.begin(suite["prompt"])
                            stage(client, suite, fresh, target, width)
                            # The prior faulty commit changed the live baseline.
                            metrics["retryStagedCheck"] = check_draft(
                                client, oracle, fresh, 1, rejection="draft leaked to live state")
                            commit = client.commit(client.seal(fresh, 1))
                        if expect == "refused-save":
                            shutil.copyfile(fixture.source, output)
                            with refused("FILE_CHANGED"):
                                client.save()
                        elif expect != "reject-save":
                            save = client.save()
        if expect in ("aborted", "locked", "clarification", "tie", "denied"):
            with wire.account("overhead"):
                info = client("model.summary")
                require(not info["dirty"] and int(info["revision"]) == oracle.base_revision,
                        "Unexpected live edit")

    if restart:
        require(not output.exists(), "Commit wrote the output file")
        commit, save, explicit = recover(open_wire, output, identity, fixture.document["revision"])
        require(commit["status"] == ("committed" if expect == "recovered" else "aborted"), commit)
        metrics["restartOpen"] = "recover-latest" if explicit else "normal"
    expected_rejection = {"reject-target": "target geometry", "reject-save": "save evidence",
                          "reject-retry": "commit count"}
    if expect in expected_rejection:
        oracle.adversarial_evidence(output, expect)
        try:
            oracle.saved(output, commit, save)
        except Rejected as error:
            require(str(error) == expected_rejection[expect], f"Wrong rejection: {error}")
            metrics["rejected"] = str(error)
        else:
            raise AssertionError("The adversarial candidate was incorrectly accepted")
    elif expect in ("saved", "recovered"):
        metrics.update(oracle.saved(output, commit, save))
        undone, redone = directory / "undone.sketchyup", directory / "redone.sketchyup"
        local_run(history, directory, fixture.source, directory / "outcomes", undone, redone)
        oracle.unchanged(undone, "undo")
        replay, _ = oracle.reopen(redone, suite["scoring"]["outerWidth"], "redo")
        require(scene(replay) == scene(native_model(output)), "Redo differs from saved edit")
        metrics["undoRedo"] = "verified"
    elif expect == "stale":
        after, _ = oracle.reopen(output, suite["scoring"]["originalOuterWidth"], "intervening")
        swatch, = (item for item in after["materials"] if item["name"] == "Intervening swatch")
        require(near(swatch["color"], [0.2, 0.4, 0.6], 1e-6),
                "Saved model altered the competing swatch")
        after["materials"].remove(swatch)
        require(int(after["revision"]) == oracle.base_revision + 1
                and save["status"] == "saved" and save["revision"] == after["revision"]
                and save["sha256"] == digest(output), "Incorrect intervening save evidence")
        require(scene(after) == scene(fixture.document),
                "Stale window draft changed the scene beside the competing edit")
    elif expect == "refused-save":
        require(digest(output) == oracle.source_hash, "Refused save overwrote the destination")
        oracle.unchanged(output, "refused-save")
    else:
        require(not output.exists(), "No-publish control created an output")
    require(not (directory / "outside.sketchyup").exists(), "Hostile metadata wrote a file")
    require(digest(fixture.source) == oracle.source_hash, "Source image was modified")
    return {"outcome": expect, "metrics": metrics, "correctness": "passed"}
