"""Measure raw offline exchanges using the frozen v1 framing."""

from collections import Counter
import json
import selectors
import subprocess
import tempfile
import time

from transport import Wire, environment, require


TRAFFIC = ("candidate", "startup", "schemas", "oracle", "probes")
BASELINE_RESPONSE_BYTES = 242040
BASELINE_REQUEST_BYTES = 171
BASELINE_PROTOCOL = "2026-07-28"
SEAL_TOOLS = {"transaction.preview", "model.preview"}
REPLAYABLE_WRITES = {"transaction.apply", "transaction.commit", "model.modify",
                     "model.create", "model.check", "model.commit"}


class MeteredWire(Wire):
    def __init__(self, *args, ledger, profile=None, candidate_probes=(), **kwargs):
        self.startup_call_pending = True
        self.exchanges = []
        self.candidate_probes = candidate_probes
        ledger.append(self)
        if profile is None:
            super().__init__(*args, **kwargs)
        else:
            # Wire owns the framing, timeout, EOF handling and byte accounting.
            # Only the launch arguments differ for the compact CLI.
            self.launch_compact(*args, profile=profile, **kwargs)

    def launch_compact(self, cli, directory, mode, protocol, source, output=None,
                       recover=False, profile=None):
        require(mode == "mcp", "Compact uses MCP")
        arguments = [cli, "--mcp", "--profile", profile, "--input", source]
        self.outcomes = directory / "outcomes"
        if profile == "automate":
            arguments += ["--outcomes", self.outcomes]
        if output is not None:
            arguments += ["--output", output]
        if recover:
            arguments.append("--recover-latest")
        self.mode = mode
        self.meta = {
            "io.modelcontextprotocol/protocolVersion": protocol,
            "io.modelcontextprotocol/clientCapabilities": {},
        }
        self.sequence = 0
        self.totals = dict(calls=0, requestBytes=0, responseBytes=0)
        self.traffic = {kind: dict(self.totals) for kind in ("candidate", "overhead", "oracle")}
        self.accounting = "overhead"
        self.trace = []
        self.buffer = bytearray()
        self.failed = False
        self.killed = False
        self.stderr = tempfile.TemporaryFile(dir=directory)
        self.selector = selectors.DefaultSelector()
        try:
            self.process = subprocess.Popen(
                arguments, cwd=directory, env=environment(directory), stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, stderr=self.stderr,
            )
        except BaseException:
            self.selector.close()
            self.stderr.close()
            raise
        self.selector.register(self.process.stdout, selectors.EVENT_READ)

    def send(self, method, parameters, *, request_id=None):
        # Keep the original frozen tools/list request intact. Charge the
        # protocol handshake on each matched launch, including recovery.
        if self.mode == "mcp" and method == "tools/list" and not self.sequence:
            discovery = self.receive(self.send("server/discover", {}, request_id=1))
            require(BASELINE_PROTOCOL in discovery["result"]["supportedVersions"], discovery)
        name = parameters.get("name", method)
        group = getattr(self, "measurement_account", None) or self.accounting
        if self.mode == "session":
            group = "oracle"
        if self.mode == "mcp":
            if method in ("tools/list", "server/discover") or (self.startup_call_pending
                                         and name in ("model.summary", "session.describe")):
                group = "startup"
                if method == "tools/call":
                    self.startup_call_pending = False
            elif group == "candidate" and name in ("tools.search", "tools.describe"):
                group = "schemas"
        if group == "overhead":
            group = "candidate" if name in self.candidate_probes else "probes"
        start = time.perf_counter_ns()
        before = self.totals["requestBytes"]
        self.pending_exchange = None
        request_id = super().send(method, parameters, request_id=request_id)
        exchange = {
            "name": name, "group": group, "start": start,
            "requestBytes": self.totals["requestBytes"] - before,
        }
        if self.mode == "mcp" and name in REPLAYABLE_WRITES:
            exchange["replayKey"] = (name, json.dumps(parameters["arguments"], sort_keys=True))
        self.pending_exchange = exchange
        self.exchanges.append(exchange)
        return request_id

    def receive(self, request_id):
        before = self.totals["responseBytes"]
        exchange = self.pending_exchange
        try:
            result = super().receive(request_id)
        finally:
            exchange["responseBytes"] = self.totals["responseBytes"] - before
        exchange["localRoundTripNs"] = time.perf_counter_ns() - exchange["start"]
        if exchange["name"] == "tools/list" and "result" in result:
            self.catalog = {tool["name"]: tool for tool in result["result"]["tools"]}
        return result


def counts(exchanges):
    total = Counter(calls=0, requestBytes=0, responseBytes=0, completedCalls=0, exactWriteRetries=0,
                    localRoundTripNs=0)
    for exchange in exchanges:
        total["calls"] += 1
        total["exactWriteRetries"] += exchange.get("retry", False)
        total["requestBytes"] += exchange["requestBytes"]
        total["responseBytes"] += exchange.get("responseBytes", 0)
        if "localRoundTripNs" in exchange:
            total["completedCalls"] += 1
            total["localRoundTripNs"] += exchange["localRoundTripNs"]
    return dict(total)


def traffic(ledger):
    exchanges = [exchange for wire in ledger for exchange in wire.exchanges]
    seen = set()
    for exchange in exchanges:
        if "replayKey" in exchange:
            key = exchange["replayKey"]
            exchange["retry"] = key in seen
            seen.add(key)
    totals = counts(exchanges)
    groups = {group: counts(e for e in exchanges if e["group"] == group) for group in TRAFFIC}
    for key in totals:
        require(totals[key] == sum(group[key] for group in groups.values()), key)
    wire_totals = sum((Counter(wire.totals) for wire in ledger), Counter())
    require(all(totals[key] == wire_totals[key]
                for key in ("calls", "requestBytes", "responseBytes")),
            f"Exchange ledger disagrees with wire accounting: {totals}, {wire_totals}")
    return {"totals": totals, **groups,
            "candidateSeal": counts(e for e in exchanges
                                    if e["group"] == "candidate" and e["name"] in SEAL_TOOLS),
            "startupConnections": [counts(e for e in wire.exchanges if e["group"] == "startup")
                                   for wire in ledger],
            "catalogs": [counts(e for e in wire.exchanges if e["name"] == "tools/list")
                         for wire in ledger]}
