#!/usr/bin/env python3
"""Integration tests for NetLab Phase 3 HTTP/1.1 server."""

import concurrent.futures
import json
import os
import socket
import subprocess
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path

BIN_DIR = Path(os.environ.get("NETLAB_BIN", "build"))
DOC_ROOT = Path(__file__).resolve().parents[2] / "apps" / "http" / "www"
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def free_tcp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class HttpIntegrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.port = free_tcp_port()
        cls.proc = subprocess.Popen(
            [str(BIN_DIR / "netlab-http-server"), str(cls.port), str(DOC_ROOT), "127.0.0.1"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        time.sleep(0.25)

    @classmethod
    def tearDownClass(cls) -> None:
        cls.proc.terminate()
        cls.proc.wait(timeout=5)

    def test_static_html_css_json(self) -> None:
        with OPENER.open(f"http://127.0.0.1:{self.port}/") as r:
            self.assertEqual(r.status, 200)
            self.assertIn("text/html", r.headers["Content-Type"])
            self.assertIn("NetLab HTTP/1.1", r.read().decode())

        with OPENER.open(f"http://127.0.0.1:{self.port}/style.css") as r:
            self.assertEqual(r.status, 200)
            self.assertIn("text/css", r.headers["Content-Type"])

        with OPENER.open(f"http://127.0.0.1:{self.port}/data.json") as r:
            self.assertEqual(r.status, 200)
            self.assertIn("application/json", r.headers["Content-Type"])
            self.assertEqual(json.loads(r.read().decode())["phase"], 3)

    def test_get_health_and_post_echo(self) -> None:
        with OPENER.open(f"http://127.0.0.1:{self.port}/api/health") as r:
            self.assertEqual(r.status, 200)
            self.assertEqual(json.loads(r.read().decode())["status"], "ok")

        req = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/api/echo",
            data=b"hello-http",
            method="POST",
        )
        with OPENER.open(req) as r:
            self.assertEqual(r.status, 200)
            self.assertEqual(json.loads(r.read().decode())["echo"], "hello-http")

    def test_status_codes_and_path_traversal(self) -> None:
        # Path traversal attempt via raw socket (urllib normalizes ../)
        with socket.create_connection(("127.0.0.1", self.port), timeout=2) as s:
            s.sendall(b"GET /../../CMakeLists.txt HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
            resp = s.recv(4096).decode()
            self.assertTrue(resp.startswith("HTTP/1.1 403 Forbidden"))

        with self.assertRaises(urllib.error.HTTPError) as ctx:
            OPENER.open(f"http://127.0.0.1:{self.port}/does-not-exist.html")
        self.assertEqual(ctx.exception.code, 404)

        req = urllib.request.Request(f"http://127.0.0.1:{self.port}/", method="DELETE")
        with self.assertRaises(urllib.error.HTTPError) as ctx2:
            OPENER.open(req)
        self.assertEqual(ctx2.exception.code, 405)

    def test_concurrent_clients(self) -> None:
        def fetch(_: int) -> int:
            with OPENER.open(f"http://127.0.0.1:{self.port}/api/health", timeout=3) as r:
                return r.status

        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            statuses = list(pool.map(fetch, range(16)))
        self.assertEqual(statuses, [200] * 16)

    def test_malformed_and_conflicting_headers_and_json_escape(self) -> None:
        # Conflicting Transfer-Encoding + Content-Length -> 400 Bad Request
        with socket.create_connection(("127.0.0.1", self.port), timeout=2) as s:
            s.sendall(
                b"POST /api/echo HTTP/1.1\r\n"
                b"Host: localhost\r\n"
                b"Content-Length: 5\r\n"
                b"Transfer-Encoding: chunked\r\n\r\n"
                b"hello"
            )
            resp = s.recv(4096).decode()
            self.assertTrue(resp.startswith("HTTP/1.1 400"))

        # JSON escaping in /api/echo
        req = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/api/echo",
            data=b'hello "world"\\test',
            method="POST",
        )
        with OPENER.open(req, timeout=3) as r:
            self.assertEqual(r.status, 200)
            payload = json.loads(r.read().decode())
            self.assertEqual(payload["echo"], 'hello "world"\\test')


if __name__ == "__main__":
    unittest.main()
