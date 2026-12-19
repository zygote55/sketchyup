"""Synchronous newline-delimited JSON-RPC over a local CLI process."""

import json
import os
import selectors
import subprocess
import time

PROTOCOL_VERSION = "2026-07-28"
_REQUEST_LIMIT = 66 * 1024
_REPLY_LIMIT = 1024 * 1024


class ClientError(Exception):
    """Base class for client and server failures."""


class ProtocolError(ClientError):
    """The CLI returned an unexpected or malformed reply."""


class RpcError(ProtocolError):
    """JSON-RPC rejected the request before returning a tool result."""

    def __init__(self, error):
        self.code = error.get("code")
        self.data = error.get("data")
        super().__init__(f"MCP {self.code}: {error.get('message')}")


class TransportError(ClientError):
    """The CLI could not be started or the exchange was interrupted."""


class Transport:
    def __init__(self, command, timeout):
        self.timeout = timeout
        self.next_id = 0
        self.pending = bytearray()
        try:
            self.process = subprocess.Popen(command, stdin=subprocess.PIPE,
                                            stdout=subprocess.PIPE, bufsize=0)
        except OSError as error:
            raise TransportError(f"Could not start SketchyUp CLI: {error}") from error
        os.set_blocking(self.process.stdin.fileno(), False)
        os.set_blocking(self.process.stdout.fileno(), False)

    def close(self):
        if self.process.stdin.closed:
            return
        self.process.stdin.close()
        try:
            self.process.wait(timeout=min(self.timeout, 2))
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
        finally:
            self.process.stdout.close()

    def exchange(self, method, params):
        if self.process.stdin.closed:
            raise TransportError("The SketchyUp CLI connection is closed")
        self.next_id += 1
        request_id = self.next_id
        request = {
            "jsonrpc": "2.0", "id": request_id, "method": method,
            "params": {"_meta": {
                "io.modelcontextprotocol/protocolVersion": PROTOCOL_VERSION,
                "io.modelcontextprotocol/clientCapabilities": {},
            }, **params},
        }
        data = json.dumps(request, ensure_ascii=False, allow_nan=False,
                          separators=(",", ":")).encode() + b"\n"
        if len(data) > _REQUEST_LIMIT:
            raise ValueError("MCP request exceeds the wire limit")
        try:
            raw = self._round_trip(data)
            reply = json.loads(raw.decode("utf-8"))
            if (not isinstance(reply, dict) or reply.get("jsonrpc") != "2.0"
                    or type(reply.get("id")) is not int or reply["id"] != request_id
                    or ("error" in reply) == ("result" in reply)):
                raise ProtocolError(f"Invalid MCP reply to {method}")
            if "error" in reply:
                error = reply["error"]
                if (not isinstance(error, dict) or type(error.get("code")) is not int
                        or not isinstance(error.get("message"), str)):
                    raise ProtocolError(f"Invalid MCP error for {method}")
                raise RpcError(error)
            if not isinstance(reply["result"], dict):
                raise ProtocolError(f"Invalid MCP result for {method}")
            return reply["result"]
        except RpcError:
            raise
        except (ValueError, RecursionError) as error:
            self.close()
            raise ProtocolError(f"Invalid JSON in MCP reply to {method}") from error
        except OSError as error:
            self.close()
            raise TransportError(f"MCP transport failed during {method}: {error}") from error
        except (ProtocolError, TransportError, KeyboardInterrupt):
            self.close()
            raise

    def _round_trip(self, data):
        deadline = time.monotonic() + self.timeout
        with selectors.DefaultSelector() as ready:
            writer = self.process.stdin.fileno()
            reader = self.process.stdout.fileno()
            ready.register(writer, selectors.EVENT_WRITE)
            remaining = memoryview(data)
            while remaining:
                self._wait(ready, deadline)
                remaining = remaining[os.write(writer, remaining):]
            ready.unregister(writer)
            ready.register(reader, selectors.EVENT_READ)
            while True:
                end = self.pending.find(b"\n")
                if 0 <= end < _REPLY_LIMIT:
                    line = bytes(self.pending[:end])
                    del self.pending[:end + 1]
                    return line
                if len(self.pending) >= _REPLY_LIMIT:
                    raise ProtocolError("MCP reply exceeds the wire limit")
                self._wait(ready, deadline)
                chunk = os.read(reader, 65536)
                if not chunk:
                    raise TransportError("SketchyUp CLI closed stdout before replying")
                self.pending.extend(chunk)

    @staticmethod
    def _wait(ready, deadline):
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not ready.select(remaining):
            raise TransportError("Timed out waiting for SketchyUp CLI")
