"""Offline HTTP coverage for the opt-in Chat Completions client."""

from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from queue import Queue
import threading
import unittest
from unittest.mock import Mock, patch

from live_provider import LiveProvider, LiveProviderError


MODEL = "fixture/model-v1"
MESSAGES = [{"role": "user", "content": "Fixture prompt"}]
TOOLS = [{"type": "function", "function": {"name": "measure", "parameters": {"type": "object"}}}]
CALL = {"id": "call_1", "type": "function", "function": {"name": "measure", "arguments": "{}"}}
TEXT = {"role": "assistant", "content": "Finished."}


def completion(message=TEXT, **fields):
    return {"model": MODEL, "choices": [{"message": message}], **fields}


@contextmanager
def serve(reply):
    requests = Queue()

    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            body = self.rfile.read(int(self.headers["Content-Length"]))
            requests.put((self.path, dict(self.headers), json.loads(body)))
            try:
                reply(self)
            except OSError:
                # The client can close before the server finishes an invalid response.
                pass

        def log_message(self, *_args):
            pass

    with HTTPServer(("127.0.0.1", 0), Handler) as server:
        worker = threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.01})
        worker.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/v1/chat/completions", requests
        finally:
            server.shutdown()
            worker.join()


def reply_with(body, status=200, headers=None):
    if isinstance(body, dict):
        body = json.dumps(body).encode("utf-8")
    if headers is None:
        headers = {"Content-Length": str(len(body))}

    def reply(handler):
        handler.send_response(status)
        for name, value in headers.items():
            handler.send_header(name, value)
        handler.end_headers()
        handler.wfile.write(body)

    return reply


class LiveProviderTests(unittest.TestCase):
    def test_post_tool_turn_without_private_fields_or_loopback_credentials(self):
        message = {"role": "assistant", "content": None, "reasoning_content": "private trace",
                   "tool_calls": [{**CALL, "index": 0, "function": {**CALL["function"],
                                                                    "debug": "private trace"}}]}
        response = completion(message, usage={"total_tokens": 23, "prompt_tokens": 20,
                                              "completion_tokens": 3}, provider="private trace")
        with serve(reply_with(response)) as (url, requests):
            with patch("live_provider.os", getenv=Mock(return_value="fixture-key")) as environment:
                result = LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
                environment.getenv.assert_not_called()
        self.assertEqual(result, {"message": {"role": "assistant", "content": None,
                                             "tool_calls": [CALL]}, "reportedTokens": 23})
        path, headers, request = requests.get_nowait()
        self.assertEqual(path, "/v1/chat/completions")
        self.assertNotIn("Authorization", headers)
        self.assertEqual(headers["Content-Type"], "application/json")
        self.assertEqual(request, {"model": MODEL, "messages": MESSAGES, "tools": TOOLS,
                                   "stream": False})

    def test_refused_or_truncated_outputs_cannot_dispatch_or_claim_success(self):
        from live_provider import _decode_reply
        for message, reason, expected in (
                ({"role": "assistant", "content": None, "refusal": "private"}, "stop", "refusal"),
                (TEXT, "content_filter", "refusal"),
                ({**TEXT, "tool_calls": [CALL]}, "length", "truncated")):
            body = completion(message, usage={"total_tokens": 19})
            body["choices"][0]["finish_reason"] = reason
            result = _decode_reply(json.dumps(body).encode(), MODEL)
            self.assertEqual(result, {"failure": "provider-" + expected, "reportedTokens": 19})

    def test_optional_bearer_only_for_remote_https(self):
        from live_provider import _headers

        for tls, host, peer in [(False, "provider.example", "8.8.8.8"),
                                (True, "localhost", "8.8.8.8"),
                                (True, "provider.example", "127.0.0.1"),
                                (True, "provider.example", "::ffff:127.0.0.1"),
                                (True, "provider.example", "192.168.1.1")]:
            with self.subTest(tls=tls, host=host, peer=peer):
                with patch("live_provider.os", getenv=Mock(return_value="fixture-key")) as environment:
                    self.assertNotIn("Authorization", _headers(tls, host, peer))
                    environment.getenv.assert_not_called()
        with patch("live_provider.os", getenv=Mock(return_value="fixture-key")) as environment:
            self.assertEqual(_headers(True, "provider.example", "8.8.8.8")["Authorization"],
                             "Bearer fixture-key")
            environment.getenv.assert_called_once_with("SKETCHYUP_BENCHMARK_API_KEY")
        with patch("live_provider.os", getenv=Mock(return_value="fixture-key\r\nprivate")):
            with self.assertRaisesRegex(LiveProviderError, "^Invalid live provider API key$"):
                _headers(True, "provider.example", "8.8.8.8")

    def test_missing_usage_total_stays_unknown_and_zero_is_preserved(self):
        for fields, total in [({}, None), ({"usage": None}, None),
                              ({"usage": {"prompt_tokens": 8}}, None),
                              ({"usage": {"total_tokens": 0}}, 0)]:
            with self.subTest(fields=fields), serve(reply_with(completion(**fields))) as (url, requests):
                result = LiveProvider(url, MODEL).turn(MESSAGES, [])
                self.assertEqual(result, {"message": TEXT, "reportedTokens": total})
                self.assertNotIn("tools", requests.get_nowait()[2])

    def test_rejects_invalid_endpoint_or_model_before_any_connection(self):
        for endpoint in ("http://localhost/v1/chat/completions", "http://127.1/v1/chat/completions",
                         "http://192.0.2.1/v1/chat/completions",
                         "https://user:fixture-secret@provider.example/v1/chat/completions",
                         "https://provider.example/v1/chat/completions?fixture-secret",
                         "https://provider.example/v1/chat/completions#fixture-secret",
                         "https://provider.example//elsewhere.example",
                         "https://provider.example:0/v1/chat/completions",
                         "https://provider.example:99999/v1/chat/completions",
                         " https://provider.example/v1/chat/completions",
                         "https://provider.example/v1/chat/completions\n"):
            with self.subTest(endpoint=endpoint), self.assertRaises(LiveProviderError) as raised:
                LiveProvider(endpoint, MODEL)
            self.assertNotIn("fixture-secret", str(raised.exception))
        with self.assertRaisesRegex(LiveProviderError, "^Invalid live provider model ID$"):
            LiveProvider("https://provider.example/v1/chat/completions", "invalid model")
        LiveProvider("http://[::1]:8080/v1/chat/completions", MODEL)

    def test_redirects_and_http_errors_make_one_direct_request(self):
        private = "fixture-secret"
        for status in (302, 307, 429, 503):
            with self.subTest(status=status):
                response = reply_with(private.encode(), status, {"Location": "/other"})
                with serve(response) as (url, requests):
                    with patch("urllib.request.getproxies", side_effect=AssertionError):
                        with self.assertRaisesRegex(LiveProviderError,
                                                    f"^Live provider returned HTTP {status}$"):
                            LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
                self.assertEqual(requests.qsize(), 1)

    def test_rejects_invalid_provider_payload_without_private_diagnostics(self):
        secret = "fixture-secret"
        cases = [
            (b"invalid fixture-secret", "response JSON"),
            (b"\xff", "response JSON"),
            ({**completion(), "model": secret}, "response model"),
            ({**completion(), "choices": []}, "choices"),
            (completion({"role": "user", "content": secret}), "assistant message"),
            (completion({"role": "assistant", "content": []}), "assistant message"),
            (completion({"role": "assistant", "content": None}), "assistant message"),
            (completion({**TEXT, "tool_calls": {}}), "assistant message"),
            (completion({**TEXT, "tool_calls": [CALL, CALL]}), "tool call"),
            (completion({**TEXT, "tool_calls": [{**CALL, "type": secret}]}), "tool call"),
            (completion({**TEXT, "tool_calls": [{**CALL, "function": {"name": "measure",
                                                                     "arguments": {}}}]}),
             "tool call"),
            (completion(usage={"total_tokens": True}), "usage"),
            (completion(usage={"total_tokens": -1}), "usage"),
            (completion(usage={"total_tokens": 3.0}), "usage"),
            (completion(usage={"prompt_tokens": secret}), "usage"),
        ]
        for response, reason in cases:
            with self.subTest(response=response), serve(reply_with(response)) as (url, _requests):
                with self.assertRaisesRegex(LiveProviderError, reason) as raised:
                    LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
                self.assertNotIn(secret, str(raised.exception))

    def test_size_limits_and_incomplete_response(self):
        with serve(reply_with(completion())) as (url, requests):
            with patch("live_provider.MAX_REQUEST_BYTES", 16):
                with self.assertRaisesRegex(LiveProviderError, "request exceeds size limit"):
                    LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
            self.assertTrue(requests.empty())
        for headers in (None, {}, {"Transfer-Encoding": "chunked"}):
            body = b" " * 64
            if headers:
                body = b"40\r\n" + body + b"\r\n0\r\n\r\n"
            with self.subTest(headers=headers), serve(reply_with(body, headers=headers)) as (url, _):
                with patch("live_provider.MAX_RESPONSE_BYTES", 32):
                    with self.assertRaisesRegex(LiveProviderError, "response exceeds size limit"):
                        LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
        body = json.dumps(completion()).encode()
        with serve(reply_with(body, headers={"Content-Length": str(len(body) + 1)})) as (url, _):
            with self.assertRaisesRegex(LiveProviderError, "Incomplete live provider response"):
                LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)

    def test_chunked_response_and_invalid_chunk_size(self):
        body = json.dumps(completion()).encode("utf-8")
        chunk = f"{len(body):x}\r\n".encode() + body + b"\r\n0\r\n\r\n"
        headers = {"Transfer-Encoding": "chunked"}
        with serve(reply_with(chunk, headers=headers)) as (url, _):
            self.assertEqual(LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)["message"], TEXT)
        with serve(reply_with(b"-1\r\nfixture-secret", headers=headers)) as (url, _):
            with self.assertRaisesRegex(LiveProviderError, "^Live provider transport failed$"):
                LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)

    def test_response_deadline_applies_across_reads(self):
        keep_writing = threading.Event()

        def drip(handler):
            handler.send_response(200)
            handler.send_header("Content-Length", "100")
            handler.end_headers()
            for _ in range(100):
                if keep_writing.wait(0.01):
                    break
                handler.wfile.write(b" ")

        with serve(drip) as (url, requests), patch("live_provider.TIMEOUT", 0.25):
            try:
                with self.assertRaisesRegex(LiveProviderError, "^Live provider request timed out$"):
                    LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
                self.assertEqual(requests.qsize(), 1)
            finally:
                keep_writing.set()

    def test_dns_deadline_prevents_a_post(self):
        unblock = threading.Event()

        def lookup(*_args, **_kwargs):
            unblock.wait(1)
            return []

        with serve(reply_with(completion())) as (url, requests):
            with patch("live_provider.socket.getaddrinfo", side_effect=lookup):
                with patch("live_provider.TIMEOUT", 0.05):
                    try:
                        with self.assertRaisesRegex(LiveProviderError,
                                                    "^Live provider request timed out$"):
                            LiveProvider(url, MODEL).turn(MESSAGES, TOOLS)
                    finally:
                        unblock.set()
            self.assertTrue(requests.empty())


if __name__ == "__main__":
    unittest.main()
