"""Local full-v1 wire adapter. Fixture setup and the oracle use --session."""

from contextlib import contextmanager, suppress
import json
import os
import re
import selectors
import signal
import subprocess
import tempfile
import time


TIMEOUT = 15


class Refused(RuntimeError):
    def __init__(self, code, message):
        super().__init__(f"{code}: {message}")
        self.code = code


class StreamClosed(AssertionError):
    pass


class StartupRefused(Refused):
    pass


def require(condition, details):
    if not condition:
        raise AssertionError(details)


def environment(directory):
    private = {"TMPDIR": directory / "tmp", "XDG_RUNTIME_DIR": directory / "runtime"}
    private.update({f"XDG_{kind}_HOME": directory / kind.lower()
                    for kind in ("CONFIG", "CACHE", "DATA", "STATE")})
    for path in private.values():
        path.mkdir(mode=0o700, exist_ok=True)
    # Keep loader, Qt resource and sanitizer settings needed by the supplied binary.
    runtime = ("PATH", "LD_LIBRARY_PATH", "LD_PRELOAD", "DYLD_LIBRARY_PATH",
               "DYLD_FALLBACK_LIBRARY_PATH", "DYLD_INSERT_LIBRARIES",
               "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QML_IMPORT_PATH",
               "QML2_IMPORT_PATH", "ASAN_OPTIONS", "LSAN_OPTIONS", "MSAN_OPTIONS",
               "TSAN_OPTIONS", "UBSAN_OPTIONS", "ASAN_SYMBOLIZER_PATH",
               "MSAN_SYMBOLIZER_PATH", "TSAN_SYMBOLIZER_PATH", "LLVM_SYMBOLIZER_PATH")
    return {
        **{key: os.environ[key] for key in runtime if key in os.environ},
        **{key: str(path) for key, path in private.items()},
        "HOME": str(directory),
        "XDG_CONFIG_DIRS": str(private["XDG_CONFIG_HOME"]),
        "XDG_DATA_DIRS": str(private["XDG_DATA_HOME"]),
        "LANG": "C.UTF-8",
    }


def local_run(program, directory, *args):
    return subprocess.run([program, *args], cwd=directory, env=environment(directory),
                          capture_output=True, timeout=TIMEOUT, check=True).stdout


class Wire:
    def __init__(self, cli, directory, mode, protocol, source=None, output=None,
                 outcomes="outcomes", recover=False):
        args = ["--input", source] if source else ["--new"]
        if output:
            args += ["--output", output]
        if recover:
            args += ["--recover-latest"]
        self.mode = mode
        self.outcomes = directory / outcomes
        self.meta = {
            "io.modelcontextprotocol/protocolVersion": protocol,
            "io.modelcontextprotocol/clientCapabilities": {},
        }
        self.sequence = 0
        self.totals = dict(calls=0, requestBytes=0, responseBytes=0)
        self.traffic = {kind: dict(self.totals) for kind in ("candidate", "overhead")}
        self.accounting = "overhead"
        self.trace = []
        self.buffer = bytearray()
        self.failed = False
        self.killed = False
        self.stderr = tempfile.TemporaryFile(dir=directory)
        self.selector = selectors.DefaultSelector()
        try:
            self.process = subprocess.Popen(
                [cli, f"--{mode}", *args, "--outcomes", outcomes],
                cwd=directory, env=environment(directory), stdin=subprocess.PIPE,
                stdout=subprocess.PIPE, stderr=self.stderr,
            )
        except BaseException:
            self.selector.close()
            self.stderr.close()
            raise
        self.selector.register(self.process.stdout, selectors.EVENT_READ)

    def __enter__(self):
        return self

    def __exit__(self, kind, error, traceback):
        try:
            if kind is None and not self.killed:
                self.process.stdin.close()
                self.process.wait(timeout=TIMEOUT)
                allowed = (0, 1) if self.failed and self.mode == "session" else (0,)
                require(self.process.returncode in allowed, self.diagnostic())
                require(not self.buffer and not self.process.stdout.read(),
                        "Unexpected extra output from CLI")
        finally:
            if self.process.poll() is None:
                self.kill()
            with suppress(BrokenPipeError):
                self.process.stdin.close()
            self.process.stdout.close()
            self.stderr.close()
            self.selector.close()

    def diagnostic(self):
        return os.pread(self.stderr.fileno(), 8192, 0).decode(errors="replace")

    @contextmanager
    def account(self, kind):
        previous = self.accounting
        self.accounting = kind
        try:
            yield
        finally:
            self.accounting = previous

    def count(self, key, amount):
        self.totals[key] += amount
        self.traffic[self.accounting][key] += amount

    def checkpoint(self, document):
        require(re.fullmatch(r"[0-9a-f]{32}", document), "Invalid document identity")
        return self.outcomes / f"{document}-1" / "OUTCOMES"

    def kill(self):
        self.process.kill()
        self.process.wait(timeout=TIMEOUT)
        self.killed = self.process.returncode == -signal.SIGKILL

    def send(self, method, parameters, *, request_id=None):
        self.sequence += 1
        if request_id is None:
            request_id = str(self.sequence)
        if self.mode == "mcp":
            request = dict(jsonrpc="2.0", id=request_id, method=method,
                           params={"_meta": self.meta, **parameters})
        else:
            request = dict(id=request_id, request=parameters)
        line = (json.dumps(request, separators=(",", ":")) + "\n").encode()
        try:
            self.process.stdin.write(line)
            self.process.stdin.flush()
        except BrokenPipeError as error:
            raise StreamClosed(f"CLI closed before sending request {request_id}") from error
        self.count("calls", 1)
        self.count("requestBytes", len(line))
        return request_id

    def receive(self, request_id):
        deadline = time.monotonic() + TIMEOUT
        while b"\n" not in self.buffer:
            if not self.selector.select(max(0, deadline - time.monotonic())):
                raise TimeoutError(f"No reply from {self.mode} request {request_id}")
            chunk = os.read(self.process.stdout.fileno(), 65536)
            if not chunk:
                raise StreamClosed(f"CLI closed request {request_id}: {self.diagnostic()}")
            self.buffer.extend(chunk)
            require(len(self.buffer) <= 4 * 1024 * 1024, "Unbounded CLI response")
        line, _, remaining = self.buffer.partition(b"\n")
        self.buffer = remaining
        self.count("responseBytes", len(line) + 1)
        envelope = json.loads(line)
        require(envelope["id"] == request_id, envelope)
        if self.mode == "mcp":
            require(envelope["jsonrpc"] == "2.0", envelope)
        return envelope

    def discovery(self):
        with self.account("overhead"):
            try:
                result = self.receive(self.send("tools/list", {}, request_id=3))["result"]
            except StreamClosed as error:
                if self.sequence == 1 and not self.buffer and self.process.wait(timeout=TIMEOUT) == 1:
                    for line in reversed(self.diagnostic().splitlines()):
                        try:
                            failure = json.loads(line)
                        except ValueError:
                            continue
                        if (isinstance(failure, dict) and failure.get("status") == "failed"
                                and isinstance(failure.get("code"), str)
                                and isinstance(failure.get("error"), str)):
                            raise StartupRefused(failure["code"], failure["error"]) from error
                raise
        require(not result.get("nextCursor"), "Full-v1 adapter needs an unpaged catalog")
        return {tool["name"] for tool in result["tools"]}

    def request(self, *, operation=None, query=None, lose_reply=False, **arguments):
        name = operation or query
        self.trace.append(name)
        fields = {"apiVersion": 1, ("operation" if operation else "query"): name, **arguments}
        params = dict(name=name, arguments=fields) if self.mode == "mcp" else fields
        request_id = self.send("tools/call", params)
        if lose_reply:
            return
        response = self.receive(request_id)
        if self.mode == "session":
            if response["ok"]:
                return response["result"]
            self.failed = True
            error = response["error"]
        elif "error" in response:
            error = response["error"]
        else:
            result = response["result"]
            if not result["isError"]:
                return result["structuredContent"]
            error = result["structuredContent"]
        raise Refused(error["code"], error["message"])


class Model:
    def __init__(self, request):
        self.request = request
        info = self.info()
        self.document = info["documentId"]
        self.revision = info["revision"]

    def info(self):
        return self.request(operation="session.describe")

    def op(self, name, **fields):
        return self.request(operation=name, documentId=self.document, **fields)

    def query(self, name, *, staged=None, **fields):
        arguments = dict(query=name, documentId=self.document,
                         expectedRevision=self.revision if not staged else staged[1], **fields)
        if staged:
            return self.op("transaction.inspect", transactionId=staged[0],
                           request=dict(apiVersion=1, **arguments))["data"]
        return self.request(**arguments)["data"]

    def items(self, name, **fields):
        items = []
        while True:
            page = self.query(name, **fields)
            items.extend(page["items"])
            if not page["nextCursor"]:
                require(len(items) == page["total"], f"Missing rows from {name}")
                return items
            fields["cursor"] = page["nextCursor"]

    def measure(self, target, space="local", **fields):
        return self.query("measure.entity", target=target, space=space, **fields)

    def begin(self, history=None):
        fields = {"history": history} if history else {}
        draft = self.op("transaction.begin", expectedRevision=self.revision, **fields)
        require(draft["stageVersion"] == draft["commandCount"] == 0, draft)
        return draft["transactionId"]

    def apply(self, draft, commands, operation_id="stage"):
        return self.op("transaction.apply", transactionId=draft, expectedVersion=0,
                       operationId=operation_id, commands=commands)

    def seal(self, draft, version=1):
        result = self.op("transaction.preview", transactionId=draft, expectedVersion=version)
        require(result["status"] == "sealed" and result["stageVersion"] == version
                and result["baseRevision"] == self.revision, "Seal changed the draft binding")
        return {key: result[key] for key in ("requestId", "payloadHash")}

    def commit(self, keys):
        receipt = self.op("transaction.commit", **keys)
        require(receipt["status"] == "committed", receipt)
        self.revision = receipt["result"]["revision"]
        return receipt

    def save(self):
        return self.op("document.save", expectedRevision=self.revision)


def props(model, target):
    return {row["key"]: row["value"]
            for row in model.items("entity.properties", target=target)}
