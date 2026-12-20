"""Optional standard-library client for non-streaming Chat Completions.

After obtaining explicit benchmark consent, construct LiveProvider(endpoint,
model) with the complete endpoint URL and the exact model ID (use the pinned
ID if the service resolves aliases). Call turn(messages, tools) with Chat
Completions lists. It returns {"message": assistant_message, "reportedTokens":
total_tokens_or_none}. Tool arguments remain strings for the caller to parse
and authorize. A missing usage total stays unknown.

Each turn makes one direct POST, with no proxy, redirect, or HTTP retry.
HTTPS uses normal certificate and hostname verification. Only a nonlocal
HTTPS peer can receive the optional SKETCHYUP_BENCHMARK_API_KEY bearer.
Plain HTTP requires a numeric loopback address. Endpoint URLs have no
userinfo, query, or fragment. The request and uncompressed response each
have a 1 MiB limit and the network deadline is 120 seconds. Failures raise
LiveProviderError with fixed diagnostics that omit private provider data.
"""

from contextlib import suppress
import http.client
import ipaddress
import json
import os
import queue
import re
import socket
import ssl
import threading
import time
from urllib.parse import urlsplit

from live_protocol import valid_identifier


MAX_REQUEST_BYTES = 1024 * 1024
MAX_RESPONSE_BYTES = 1024 * 1024
TIMEOUT = 120
API_KEY_ENV = "SKETCHYUP_BENCHMARK_API_KEY"

_BEARER = re.compile(r"[A-Za-z0-9._~+/-]+=*")


class LiveProviderError(RuntimeError):
    """A failure safe to report without provider request or response details."""


class _Response(http.client.HTTPResponse):
    def _read_next_chunk_size(self):
        size = super()._read_next_chunk_size()
        # A negative size would reach the buffered reader as an unbounded read.
        if size < 0:
            raise http.client.HTTPException
        return size


def _ip_address(host):
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        return None
    if isinstance(address, ipaddress.IPv6Address) and address.ipv4_mapped:
        return address.ipv4_mapped
    return address


def _parse_endpoint(endpoint):
    error = "Invalid live provider endpoint"
    if not isinstance(endpoint, str) or not re.fullmatch(r"[!-~]{1,2048}", endpoint):
        raise LiveProviderError(error)
    if any(character in endpoint for character in "\\?#@"):
        raise LiveProviderError(error)
    try:
        parts = urlsplit(endpoint)
        host, port = parts.hostname, parts.port
    except ValueError:
        raise LiveProviderError(error) from None
    if (parts.scheme not in ("https", "http") or not host or "%" in host
            or not parts.path.startswith("/") or parts.path.startswith("//") or port == 0):
        raise LiveProviderError(error)
    address = _ip_address(host)
    if parts.scheme == "http" and (address is None or not address.is_loopback):
        raise LiveProviderError("Live provider HTTP requires a numeric loopback address")
    return parts


def _encode_request(model, messages, tools):
    if not isinstance(messages, list) or not isinstance(tools, list):
        raise LiveProviderError("Live provider requires message and tool lists")
    request = {"model": model, "messages": messages, "stream": False}
    if tools:
        request["tools"] = tools
    body = bytearray()
    try:
        for chunk in json.JSONEncoder(allow_nan=False, separators=(",", ":")).iterencode(request):
            if len(body) + len(chunk) > MAX_REQUEST_BYTES:
                raise LiveProviderError("Live provider request exceeds size limit")
            body.extend(chunk.encode("ascii"))
    except (TypeError, ValueError, RecursionError):
        raise LiveProviderError("Invalid live provider request JSON") from None
    return bytes(body)


def _remaining(deadline):
    remaining = deadline - time.monotonic()
    if remaining <= 0:
        raise TimeoutError
    return remaining


def _resolve(host, port, deadline):
    # getaddrinfo has no socket timeout. The daemon only resolves addresses,
    # so it cannot connect or send anything after the caller's deadline.
    result = queue.Queue(maxsize=1)

    def lookup():
        try:
            result.put(socket.getaddrinfo(host, port, type=socket.SOCK_STREAM))
        except OSError:
            result.put([])

    threading.Thread(target=lookup, daemon=True).start()
    try:
        return result.get(timeout=_remaining(deadline))
    except queue.Empty:
        raise TimeoutError from None


def _connect(host, port, deadline):
    for family, kind, protocol, _, address in _resolve(host, port, deadline):
        timeout = _remaining(deadline)
        with suppress(OSError):
            connection = socket.socket(family, kind, protocol)
            try:
                connection.settimeout(timeout)
                connection.connect(address)
            except BaseException:
                connection.close()
                raise
            return connection
    raise OSError


def _interrupt(connection):
    with suppress(OSError):
        # Leave the TLS object intact while waking its blocked socket reads.
        socket.socket.shutdown(connection, socket.SHUT_RDWR)


def _headers(tls, host, peer):
    headers = {"Content-Type": "application/json", "Accept": "application/json",
               "Connection": "close"}
    address = _ip_address(peer)
    hostname = host.rstrip(".")
    if (tls and address is not None and address.is_global and not address.is_multicast
            and hostname != "localhost" and not hostname.endswith(".localhost")):
        key = os.getenv(API_KEY_ENV)
        if key:
            if len(key) > 4096 or not _BEARER.fullmatch(key):
                raise LiveProviderError("Invalid live provider API key")
            headers["Authorization"] = "Bearer " + key
    return headers


def _read_response(response):
    if response.status != 200:
        raise LiveProviderError(f"Live provider returned HTTP {response.status}")
    if response.getheader("Content-Encoding", "identity").lower() != "identity":
        raise LiveProviderError("Unsupported live provider content encoding")
    length = response.length
    if length is not None and length > MAX_RESPONSE_BYTES:
        raise LiveProviderError("Live provider response exceeds size limit")
    body = response.read(MAX_RESPONSE_BYTES + 1)
    if len(body) > MAX_RESPONSE_BYTES:
        raise LiveProviderError("Live provider response exceeds size limit")
    if length is not None and len(body) != length:
        raise LiveProviderError("Incomplete live provider response")
    return body


def _reject_constant(_value):
    raise ValueError


def _decode_reply(body, model):
    try:
        reply = json.loads(body.decode("utf-8"), parse_constant=_reject_constant)
    except (ValueError, RecursionError):
        raise LiveProviderError("Invalid live provider response JSON") from None

    if not isinstance(reply, dict) or reply.get("model") != model:
        raise LiveProviderError("Unexpected live provider response model")
    choices = reply.get("choices")
    if not isinstance(choices, list) or len(choices) != 1 or not isinstance(choices[0], dict):
        raise LiveProviderError("Invalid live provider choices")
    message = choices[0].get("message")
    if not isinstance(message, dict) or message.get("role") != "assistant":
        raise LiveProviderError("Invalid live provider assistant message")
    usage = reply.get("usage")
    total = None
    if usage is not None:
        if not isinstance(usage, dict):
            raise LiveProviderError("Invalid live provider usage")
        for key in ("total_tokens", "prompt_tokens", "completion_tokens"):
            if key in usage and (type(usage[key]) is not int or usage[key] < 0):
                raise LiveProviderError("Invalid live provider usage")
        total = usage.get("total_tokens")
    reason = choices[0].get("finish_reason")
    if message.get("refusal") or reason == "content_filter":
        return {"failure": "provider-refusal", "reportedTokens": total}
    if reason == "length":
        return {"failure": "provider-truncated", "reportedTokens": total}
    if reason is not None and reason != ("tool_calls" if message.get("tool_calls") else "stop"):
        raise LiveProviderError("Unexpected live provider finish reason")
    content = message.get("content")
    calls = message.get("tool_calls")
    if (content is not None and not isinstance(content, str)
            or calls is not None and not isinstance(calls, list)
            or content is None and not calls
            or message.get("function_call") is not None):
        raise LiveProviderError("Invalid live provider assistant message")
    clean_message = {"role": "assistant", "content": content}
    if calls:
        clean_calls = []
        seen_ids = set()
        for call in calls:
            if not isinstance(call, dict) or call.get("type") != "function":
                raise LiveProviderError("Invalid live provider tool call")
            call_id, function = call.get("id"), call.get("function")
            if (not valid_identifier(call_id)
                    or call_id in seen_ids or not isinstance(function, dict)):
                raise LiveProviderError("Invalid live provider tool call")
            name, arguments = function.get("name"), function.get("arguments")
            if (not valid_identifier(name)
                    or not isinstance(arguments, str)):
                raise LiveProviderError("Invalid live provider tool call")
            seen_ids.add(call_id)
            clean_calls.append({"id": call_id, "type": "function",
                                "function": {"name": name, "arguments": arguments}})
        clean_message["tool_calls"] = clean_calls

    return {"message": clean_message, "reportedTokens": total}


class LiveProvider:
    def __init__(self, endpoint, model):
        self._endpoint = _parse_endpoint(endpoint)
        if not valid_identifier(model):
            raise LiveProviderError("Invalid live provider model ID")
        self._model = model

    def turn(self, messages, tools):
        body = _encode_request(self._model, messages, tools)
        tls = self._endpoint.scheme == "https"
        host = self._endpoint.hostname
        port = self._endpoint.port or (443 if tls else 80)
        deadline = time.monotonic() + TIMEOUT
        request = http.client.HTTPConnection(host, port, timeout=TIMEOUT)
        request.response_class = _Response
        request.auto_open = False
        try:
            with _connect(host, port, deadline) as network:
                peer = network.getpeername()[0]
                if not tls and not _ip_address(peer).is_loopback:
                    raise LiveProviderError("Live provider HTTP requires a numeric loopback address")
                # An explicit context avoids exporting TLS secrets through SSLKEYLOGFILE.
                if tls:
                    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
                    context.load_default_certs()
                    network.settimeout(_remaining(deadline))
                    network = context.wrap_socket(network, server_hostname=host)
                with network:
                    timer = threading.Timer(_remaining(deadline), _interrupt, args=(network,))
                    timer.daemon = True
                    timer.start()
                    try:
                        headers = _headers(tls, host, peer)
                        headers["Host"] = self._endpoint.netloc
                        request.sock = network
                        request.request("POST", self._endpoint.path, body=body, headers=headers)
                        with request.getresponse() as response:
                            reply = _read_response(response)
                        _remaining(deadline)
                    finally:
                        timer.cancel()
        except (OSError, http.client.HTTPException, LiveProviderError) as error:
            if isinstance(error, TimeoutError) or time.monotonic() >= deadline:
                raise LiveProviderError("Live provider request timed out") from None
            if isinstance(error, LiveProviderError):
                raise
            raise LiveProviderError("Live provider transport failed") from None
        finally:
            request.close()
        return _decode_reply(reply, self._model)
