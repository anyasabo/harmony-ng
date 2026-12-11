#!/usr/bin/env python3
"""tests/hub_harness.py: the HTTP log (HUB_HTTP_LOG) for tests/check_openapi_responses.py"""

import http.server
import importlib
import json
import os
import pathlib
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        ctype, body = {"/json": ("application/json", b'{"a": 1}'), "/text": ("text/plain", b"123")}[self.path]
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


class HttpLog(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.port = cls.server.server_address[1]

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()

    def harness(self, log):
        os.environ["HUB_HTTP_LOG"] = str(log)
        try:
            import hub_harness
            return importlib.reload(hub_harness)
        finally:
            del os.environ["HUB_HTTP_LOG"]

    def test_each_exchange_is_logged_with_its_body_as_sent(self):
        with tempfile.TemporaryDirectory() as d:
            log = pathlib.Path(d) / "http.jsonl"
            h = self.harness(log)
            self.assertEqual(h._http("127.0.0.1", self.port, "GET", "/json", None, {}, 5), (200, {"a": 1}))
            self.assertEqual(h._http("127.0.0.1", self.port, "GET", "/text", None, {}, 5)[0], 200)
            lines = [json.loads(x) for x in log.read_text().splitlines()]
        self.assertEqual(lines[0]["body"], {"a": 1})
        self.assertEqual(lines[1]["body"], "123")  # text/plain stays text
        self.assertEqual(lines[1]["content_type"], "text/plain")

    def test_a_log_that_cannot_be_written_fails_loudly(self):
        # It must not look like a connection error (status 0) to the test that made the request
        h = self.harness("/nonexistent/dir/http.jsonl")
        with self.assertRaises(OSError):
            h._http("127.0.0.1", self.port, "GET", "/json", None, {}, 5)


if __name__ == "__main__":
    unittest.main()
