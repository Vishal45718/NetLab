#!/usr/bin/env python3
"""Integration tests for NetLab Phase 7 HTTP Reverse Proxy & Load Balancer."""

import concurrent.futures
import json
import os
import socket
import subprocess
import time
import unittest
import urllib.request
from pathlib import Path

BIN_DIR = Path(os.environ.get("NETLAB_BIN", "build"))
DOC_ROOT = Path(__file__).resolve().parents[2] / "apps" / "http" / "www"
OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def free_tcp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class ProxyIntegrationTests(unittest.TestCase):
    def test_round_robin_and_failover_with_three_backends(self) -> None:
        b_ports = [free_tcp_port() for _ in range(3)]
        backends = [
            subprocess.Popen(
                [str(BIN_DIR / "netlab-http-server"), str(p), str(DOC_ROOT), "127.0.0.1"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            for p in b_ports
        ]
        proxy_port = free_tcp_port()
        proxy = subprocess.Popen(
            [str(BIN_DIR / "netlab-reverse-proxy"), str(proxy_port)] +
            [f"127.0.0.1:{p}" for p in b_ports],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            time.sleep(0.35)

            # 1. Send 9 concurrent requests -> should distribute 3 each across 3 backends
            def fetch(_: int) -> int:
                with OPENER.open(f"http://127.0.0.1:{proxy_port}/api/health", timeout=3) as r:
                    return r.status

            with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
                statuses = list(pool.map(fetch, range(9)))
            self.assertEqual(statuses, [200] * 9)

            with OPENER.open(f"http://127.0.0.1:{proxy_port}/proxy/metrics", timeout=3) as r:
                metrics = json.loads(r.read().decode())
            counts = [b["requests"] for b in metrics["backends"]]
            self.assertEqual(sum(counts), 9)
            self.assertTrue(all(c >= 2 for c in counts), f"Uneven distribution: {counts}")

            # 2. Kill backend 0 -> proxy should fail over to backends 1 and 2
            backends[0].terminate()
            backends[0].wait(timeout=5)
            for _ in range(4):
                with OPENER.open(f"http://127.0.0.1:{proxy_port}/api/health", timeout=3) as r:
                    self.assertEqual(r.status, 200)

            # 3. Kill remaining backends -> proxy should return 502 Bad Gateway
            for b in backends[1:]:
                b.terminate()
                b.wait(timeout=5)
            with self.assertRaises(urllib.error.HTTPError) as ctx:
                OPENER.open(f"http://127.0.0.1:{proxy_port}/api/health", timeout=3)
            self.assertEqual(ctx.exception.code, 502)
        finally:
            proxy.terminate()
            proxy.wait(timeout=5)
            for b in backends:
                if b.poll() is None:
                    b.terminate()
                    b.wait(timeout=5)


if __name__ == "__main__":
    unittest.main()
