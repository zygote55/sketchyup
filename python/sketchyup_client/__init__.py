"""Drive the local SketchyUp compact MCP file interface with explicit effects."""

from copy import deepcopy
from dataclasses import dataclass
import math
import os
import re

from ._transport import (ClientError, PROTOCOL_VERSION, ProtocolError, RpcError,
                         Transport, TransportError)

__version__ = "1.0.0"
__all__ = [
    "Client", "ClientError", "CompatibilityError", "Draft", "Identity",
    "OutcomeUnconfirmed", "ProtocolError", "RpcError", "ToolError",
    "TransportError", "step", "step_output", "target_ref",
]

_READ_TOOLS = {"model.summary", "model.inspect", "tools.search", "tools.describe"}
_DRAFT_TOOLS = {"model.draft_begin", "model.create", "model.modify", "model.check",
                "model.preview", "model.discard", "model.commit", "model.status",
                "model.reconcile"}
_ID_FIELDS = ("documentId", "epoch", "requestId", "payloadHash")


class CompatibilityError(ClientError):
    """The requested compact profile, version, or capability is unavailable."""


class ToolError(ClientError):
    """The executable rejected a tool call, with its original compact diagnostic."""

    def __init__(self, name, diagnostic):
        self.tool = name
        self.code = diagnostic["code"]
        self.path = diagnostic.get("path", "")
        self.effects = diagnostic.get("effects", {})
        self.details = diagnostic.get("details", {})
        super().__init__(f"{name}: {self.code} {self.path} {diagnostic['message']}".strip())


class OutcomeUnconfirmed(ClientError):
    """A durable operation lacks a verified reply. Retain identity for recovery."""

    def __init__(self, tool, identity):
        self.tool = tool
        self.identity = identity
        super().__init__(f"{tool}: outcome unconfirmed for request {identity.request_id}")


def _decimal(value, *, positive=False):
    return (isinstance(value, str) and len(value) <= 20
            and re.fullmatch(r"(0|[1-9][0-9]*)", value) is not None
            and int(positive) <= int(value) < 2**64)


@dataclass(frozen=True)
class Identity:
    """The server-issued durable identity. Preserve all four fields across restarts."""

    document_id: str
    epoch: str
    request_id: str
    payload_hash: str

    def __post_init__(self):
        if (not isinstance(self.document_id, str)
                or not re.fullmatch(r"[0-9a-f]{32}", self.document_id)
                or not _decimal(self.epoch, positive=True)
                or not _decimal(self.request_id, positive=True)
                or not isinstance(self.payload_hash, str)
                or not re.fullmatch(r"[0-9a-f]{64}", self.payload_hash)):
            raise ValueError("Invalid compact durable identity")

    @classmethod
    def from_wire(cls, receipt):
        return cls(*(receipt[key] for key in _ID_FIELDS))

    def to_wire(self):
        return dict(zip(_ID_FIELDS, (self.document_id, self.epoch, self.request_id,
                                     self.payload_hash)))


def target_ref(target):
    """Reference an item returned by find in the connection that issued it."""
    return {"targetHandle": target["targetHandle"]}


def step(step_id, command, **arguments):
    """Build one explicit ordered edit or assertion step."""
    return {"stepId": step_id, "input": {"command": command, **arguments}}


def step_output(step_id, output):
    """Refer to a declared output of an earlier step in the same draft."""
    return {"stepId": step_id, "output": output}


class Client:
    """One synchronous file session. Context exit closes the CLI connection."""

    def __init__(self, input_file, *, cli="sketchyup-cli", profile="inspect",
                 outcomes=None, output=None, recover_latest=False, timeout=15):
        if profile == "inspect":
            if outcomes is not None or output is not None or recover_latest:
                raise ValueError("Inspect accepts only an input file")
        elif profile == "automate":
            if outcomes is None:
                raise ValueError("Automate requires an outcome directory")
        else:
            raise ValueError(f"Unsupported file profile {profile!r}")
        if not math.isfinite(timeout) or timeout <= 0:
            raise ValueError("timeout must be finite and positive")
        command = [os.fspath(cli), "--mcp", "--profile", profile,
                   "--input", os.fspath(input_file)]
        if outcomes is not None:
            command += ["--outcomes", os.fspath(outcomes)]
        if output is not None:
            command += ["--output", os.fspath(output)]
        if recover_latest:
            command.append("--recover-latest")
        self._transport = Transport(command, timeout)
        try:
            self._discover(profile, output is not None)
        except BaseException:
            self.close()
            raise

    def _discover(self, profile, save):
        try:
            discovery = self._transport.exchange("server/discover", {})
        except RpcError as error:
            if error.code in (-32022, -32601, -32602):
                raise CompatibilityError(f"CLI rejected MCP {PROTOCOL_VERSION}: {error}") from error
            raise
        versions = discovery.get("supportedVersions")
        capabilities = discovery.get("capabilities")
        compact_version = discovery.get("compactVersion", 1)
        if (not isinstance(versions, list) or PROTOCOL_VERSION not in versions
                or type(compact_version) is not int or compact_version != 1
                or not isinstance(capabilities, dict)
                or not isinstance(capabilities.get("tools"), dict)):
            raise CompatibilityError("CLI does not advertise a supported compact MCP handshake")

        listing = self._transport.exchange("tools/list", {})
        tools = listing.get("tools")
        if (listing.get("resultType") != "complete" or "nextCursor" in listing
                or not isinstance(tools, list)):
            raise CompatibilityError("CLI did not return a complete tool catalog")
        self._tools = {}
        for tool in tools:
            if (not isinstance(tool, dict) or not isinstance(tool.get("name"), str)
                    or tool["name"] in self._tools
                    or not isinstance(tool.get("inputSchema"), dict)):
                raise CompatibilityError("CLI returned an invalid tool catalog")
            self._tools[tool["name"]] = tool

        automate = profile == "automate"
        required = _READ_TOOLS | (_DRAFT_TOOLS if automate else set())
        if save:
            required.add("model.save")
        denied = set() if automate else _DRAFT_TOOLS.copy()
        if not save:
            denied.add("model.save")
        missing = required - self._tools.keys()
        unexpected = denied & self._tools.keys()
        if missing or unexpected:
            raise CompatibilityError(
                f"Incompatible {profile} catalog; missing {sorted(missing)}, "
                f"unexpected {sorted(unexpected)}")
        state = self.summary()
        grants = state.get("grants")
        if (state.get("binding") != "file" or state.get("profile") != profile
                or not isinstance(grants, dict) or grants.get("inspect") is not True
                or grants.get("automate") is not automate or grants.get("save") is not save
                or grants.get("image") is not False or grants.get("export") is not False
                or (automate and not _decimal(state.get("epoch"), positive=True))):
            raise CompatibilityError(f"CLI summary does not match the requested {profile} grants")
        self.document_id = state["documentId"]
        self.epoch = state.get("epoch")

    @property
    def tools(self):
        """Names advertised by the current grant-filtered catalog."""
        return frozenset(self._tools)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        """Release process-local state by closing the CLI connection."""
        self._transport.close()

    def _call(self, name, /, **arguments):
        if name not in self._tools:
            raise CompatibilityError(f"{name} is unavailable for this file binding")
        reply = self._transport.exchange("tools/call", {"name": name, "arguments": arguments})
        result = reply.get("structuredContent")
        is_error = reply.get("isError")
        if (reply.get("resultType") != "complete" or not isinstance(result, dict)
                or type(is_error) is not bool):
            raise ProtocolError(f"Invalid structured result for {name}")
        if is_error:
            if (not all(isinstance(result.get(key), str) for key in ("code", "message", "path"))
                    or not all(isinstance(result.get(key), dict) for key in ("effects", "details"))):
                raise ProtocolError(f"Invalid compact error for {name}")
            raise ToolError(name, result)
        return result

    def summary(self):
        state = self._call("model.summary")
        document = state.get("documentId")
        if (not isinstance(document, str) or not re.fullmatch(r"[0-9a-f]{32}", document)
                or not _decimal(state.get("revision"))
                or document != getattr(self, "document_id", document)):
            raise ProtocolError("Invalid compact model summary")
        return state

    def describe(self, name):
        return self._call("tools.describe", name=name)

    def search(self, **arguments):
        """Read one catalog page. Pass its nextCursor as cursor for the next page."""
        return self._call("tools.search", **arguments)

    def search_pages(self, **arguments):
        return _pages(self.search, arguments)

    def find(self, *, expected_revision=None, **arguments):
        """Find model targets and obtain opaque, connection-owned handles."""
        if expected_revision is not None:
            arguments["expectedRevision"] = expected_revision
        return self._call("model.find", documentId=self.document_id, **arguments)

    def find_pages(self, *, expected_revision, **arguments):
        return _pages(self.find, dict(arguments, expected_revision=expected_revision))

    def inspect(self, query, *, expected_revision=None, **arguments):
        scope = {"documentId": self.document_id}
        if expected_revision is not None:
            scope["expectedRevision"] = expected_revision
        return self._call("model.inspect", query=query, arguments=arguments, **scope)

    def inspect_pages(self, query, *, expected_revision, **arguments):
        def read_page(**params):
            return self.inspect(query, expected_revision=expected_revision, **params)

        return _pages(read_page, arguments, cursor_in_data=True)

    def begin(self, expected_revision, *, ttl_seconds=None, history=None):
        """Explicitly open a private draft on the stated revision."""
        arguments = {"documentId": self.document_id, "expectedRevision": expected_revision}
        if ttl_seconds is not None:
            arguments["ttlSeconds"] = ttl_seconds
        if history is not None:
            arguments["history"] = history
        receipt = self._call("model.draft_begin", **arguments)
        return Draft(self, receipt)

    def status(self, identity):
        """Observe this request's outcome without publishing or aborting it."""
        return self._durable("model.status", identity)

    def reconcile(self, identity):
        """Explicitly reconcile only the original durable identity."""
        return self._durable("model.reconcile", identity)

    def commit(self, identity):
        """Publish or retrieve the outcome of the specified sealed request."""
        return self._durable("model.commit", identity)

    def abort(self, identity):
        """Cancel a sealed request or retrieve its existing terminal outcome."""
        return self._durable("model.discard", identity)

    def _durable(self, name, identity):
        fields = identity.to_wire()
        try:
            result = self._call(name, **fields)
            status = result.get("status")
            expected = fields.copy()
            if status == "unknown":
                del expected["payloadHash"]
                if result.get("reconciliationRequired") is not True:
                    raise ProtocolError(f"Missing reconciliation flag from {name}")
            elif status not in ("pending", "committed", "aborted"):
                raise ProtocolError(f"Invalid durable outcome from {name}")
            if any(result.get(key) != value for key, value in expected.items()):
                raise ProtocolError(f"Mismatched durable identity from {name}")
            return result
        except ToolError as error:
            if "unknown" in error.effects.values():
                raise OutcomeUnconfirmed(name, identity) from error
            raise
        except RpcError:
            raise
        except (TransportError, ProtocolError) as error:
            raise OutcomeUnconfirmed(name, identity) from error

    def save(self, expected_revision):
        """Write the stated live revision to the launch-bound destination."""
        return self._call("model.save", documentId=self.document_id,
                          expectedRevision=expected_revision)


class Draft:
    """A private draft whose handle is valid only on its originating client."""

    def __init__(self, client, receipt):
        self._client = client
        self.handle = receipt["draftHandle"]
        self.base_revision = receipt["baseRevision"]
        self.stage_version = receipt["stageVersion"]
        self._identity = None

    def append(self, kind, steps, *, expected_version, operation_id):
        """Append create, modify or check steps. Retry with the same arguments."""
        if kind not in ("create", "modify", "check"):
            raise ValueError(f"Unknown append kind {kind!r}")
        receipt = self._client._call(
            f"model.{kind}", draftHandle=self.handle, expectedVersion=expected_version,
            operationId=operation_id, steps=list(steps),
        )
        self.stage_version = receipt["currentVersion"]
        return receipt

    def seal(self, expected_version):
        """Seal the exact stage version and return its durable identity."""
        receipt = self._client._call("model.preview", draftHandle=self.handle,
                                     expectedVersion=expected_version)
        try:
            identity = Identity.from_wire(receipt)
        except (ValueError, KeyError) as error:
            raise ProtocolError("Invalid durable identity from model.preview") from error
        if (receipt.get("status") != "sealed" or receipt.get("draftHandle") != self.handle
                or receipt.get("stageVersion") != expected_version
                or identity.document_id != self._client.document_id
                or identity.epoch != self._client.epoch):
            raise ProtocolError("Mismatched seal receipt from model.preview")
        self._identity = identity
        return identity

    def abort(self):
        """Discard this owned draft or cancel its sealed request."""
        if self._identity is not None:
            return self._client.abort(self._identity)
        return self._client._call("model.discard", draftHandle=self.handle)


def _pages(read_page, arguments, *, cursor_in_data=False):
    """Keep the query fixed while following connection-local cursor tokens."""
    arguments = deepcopy(arguments)

    def walk():
        seen = {arguments["cursor"]} if "cursor" in arguments else set()
        while True:
            page = read_page(**arguments)
            envelope = page["data"] if cursor_in_data else page
            cursor = envelope.get("nextCursor")
            if cursor is not None:
                if not isinstance(cursor, str) or not cursor or cursor in seen:
                    raise ProtocolError("Invalid or repeated pagination cursor")
                seen.add(cursor)
            yield page
            if cursor is None:
                return
            arguments["cursor"] = cursor

    return walk()
