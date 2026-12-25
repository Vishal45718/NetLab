#!/usr/bin/env python3
"""Integration tests for NetLab Phase 2 UDP binaries."""

import os
import socket
import subprocess
import time
import unittest
from pathlib import Path

BIN_DIR = Path(os.environ.get("NETLAB_BIN", "build"))


def free_udp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class UdpIntegrationTests(unittest.TestCase):
    def test_udp_echo_server_and_client(self) -> None:
        port = free_udp_port()
        srv = subprocess.Popen(
            [str(BIN_DIR / "netlab-udp-echo-server"), str(port), "127.0.0.1"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            time.sleep(0.2)
            res = subprocess.run(
                [str(BIN_DIR / "netlab-udp-echo-client"), "127.0.0.1", str(port), "hello-udp"],
                capture_output=True,
                text=True,
                timeout=5,
                check=True,
            )
            self.assertEqual(res.stdout.strip(), "hello-udp")
        finally:
            srv.terminate()
            srv.wait(timeout=5)

    def test_udp_chat_server_registration_and_broadcast(self) -> None:
        port = free_udp_port()
        srv = subprocess.Popen(
            [str(BIN_DIR / "netlab-udp-chat-server"), str(port), "127.0.0.1"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            time.sleep(0.2)
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as alice, \
                 socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as bob:
                alice.settimeout(2.0)
                bob.settimeout(2.0)

                alice.sendto(b"JOIN alice", ("127.0.0.1", port))
                self.assertEqual(alice.recvfrom(1024)[0], b"OK alice")

                bob.sendto(b"JOIN bob", ("127.0.0.1", port))
                self.assertEqual(bob.recvfrom(1024)[0], b"OK bob")
                self.assertEqual(alice.recvfrom(1024)[0], b"* bob joined")

                alice.sendto(b"hi bob", ("127.0.0.1", port))
                self.assertEqual(bob.recvfrom(1024)[0], b"[alice] hi bob")

                bob.sendto(b"PING", ("127.0.0.1", port))
                self.assertEqual(bob.recvfrom(1024)[0], b"PONG")

                alice.sendto(b"LEAVE", ("127.0.0.1", port))
                self.assertEqual(bob.recvfrom(1024)[0], b"* alice left")
        finally:
            srv.terminate()
            srv.wait(timeout=5)


if __name__ == "__main__":
    unittest.main()
