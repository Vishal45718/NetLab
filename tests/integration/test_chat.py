#!/usr/bin/env python3
"""End-to-end tests against the real server and client binaries (stdlib only)."""
import os, re, resource, signal, socket, struct, subprocess, threading, time, unittest

BIN = os.environ.get("NETLAB_BIN", "build")
SERVER = os.path.join(BIN, "netlab-chat-server")
CLIENT = os.path.join(BIN, "netlab-chat-client")


class Server:
    def __init__(self, *args, preexec=None):
        self.proc = subprocess.Popen([SERVER, "--port", "0", *args], stderr=subprocess.PIPE,
                                     text=True, preexec_fn=preexec)
        first = self.proc.stderr.readline()
        match = re.search(r"listening on [\d.]+:(\d+)", first)
        assert match, first
        self.port = int(match.group(1))
        self.log = [first]
        self.reader = threading.Thread(target=lambda: self.log.extend(self.proc.stderr), daemon=True)
        self.reader.start()

    def stop(self, sig=signal.SIGTERM):
        if self.proc.poll() is None:
            self.proc.send_signal(sig)
        code = self.proc.wait(timeout=5)
        self.reader.join(timeout=5)
        self.proc.stderr.close()
        return code


class Peer:
    def __init__(self, port, welcome=True, rcvbuf=None):
        self.sock = socket.socket()
        if rcvbuf:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
        self.sock.settimeout(5)
        self.sock.connect(("127.0.0.1", port))
        self.buf = b""
        if welcome:
            self.nick = re.search(r"welcome (\S+);", self.line()).group(1)

    def send(self, data):
        self.sock.sendall(data.encode() if isinstance(data, str) else data)

    def line(self):
        while b"\n" not in self.buf:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise EOFError
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode(errors="replace")

    def until(self, text):
        while True:
            line = self.line()
            if text in line:
                return line

    def close(self):
        self.sock.close()


class ChatTests(unittest.TestCase):
    def start(self, *args, **kw):
        server = Server(*args, **kw)
        # A crash or sanitizer report gives a non-zero exit code and fails the test.
        self.addCleanup(lambda: self.assertEqual(server.stop(), 0, "".join(server.log)[-3000:]))
        return server

    def peer(self, server, **kw):
        p = Peer(server.port, **kw)
        self.addCleanup(p.close)
        return p

    def test_broadcast_excludes_sender(self):
        s = self.start()
        a, b, c = self.peer(s), self.peer(s), self.peer(s)
        a.send("hello\n")
        for other in (b, c):
            self.assertEqual(other.until("hello"), f"[{a.nick}] hello")
        b.send("reply\n")
        self.assertEqual(a.until("["), f"[{b.nick}] reply")  # never saw its own "hello"

    def test_fragmented_and_coalesced_input(self):
        s = self.start()
        a, b = self.peer(s), self.peer(s)
        for piece in ("fr", "ag", "ment\none\ntwo\r\n"):
            a.send(piece)
            time.sleep(0.02)
        for expected in ("fragment", "one", "two"):
            self.assertEqual(b.until("["), f"[{a.nick}] {expected}")

    def test_commands(self):
        s = self.start()
        a, b = self.peer(s), self.peer(s)
        a.send("/nick alice\n")
        a.until("you are now alice")
        b.until("is now alice")
        b.send("/nick alice\n")
        b.until("ERR nickname in use")
        b.send("/nick bad name\n")
        b.until("ERR nickname must")
        b.send("/who\n")
        self.assertIn("alice", b.until("online:"))
        b.send("/bogus\n/help\n")
        b.until("ERR unknown command /bogus")
        b.until("commands:")

    def test_quit_and_abrupt_reset(self):
        s = self.start()
        a, b, c = self.peer(s), self.peer(s), self.peer(s)
        b.send("/quit\n")
        b.until("* bye")
        self.assertRaises(EOFError, b.line)
        a.until(f"{b.nick} left")
        c.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        c.close()  # sends RST
        a.until(f"{c.nick} left")
        self.assertIsNone(s.proc.poll())

    def test_line_limit(self):
        s = self.start()
        a, b = self.peer(s), self.peer(s)
        a.send("x" * 1024 + "\n")
        self.assertTrue(b.until("[").endswith("x" * 1024))
        a.send("y" * 1025)
        a.until("ERR line too long")
        self.assertRaises(EOFError, a.line)

    def test_server_full(self):
        s = self.start("--max-clients", "1")
        self.peer(s)
        extra = self.peer(s, welcome=False)
        self.assertEqual(extra.line(), "ERR server full")
        done = subprocess.run([CLIENT, "127.0.0.1", str(s.port)], stdin=subprocess.PIPE,
                              capture_output=True, timeout=5)
        self.assertEqual(done.returncode, 1, done.stderr)

    def test_slow_reader_is_dropped(self):
        s = self.start()
        slow, fast, sink = self.peer(s, rcvbuf=4096), self.peer(s), self.peer(s)
        payload = ("z" * 1000 + "\n") * 100
        left = False
        for _ in range(100):  # up to 10 MB, far beyond kernel buffers plus the outbox
            fast.send(payload)
            for _ in range(100):
                line = sink.line()
                while not line.startswith("["):
                    left = left or f"{slow.nick} left" in line
                    line = sink.line()
            if left:
                break
        self.assertTrue(left)

    def test_fd_exhaustion_does_not_spin(self):
        s = self.start(preexec=lambda: resource.setrlimit(resource.RLIMIT_NOFILE, (12, 12)))
        peers = [self.peer(s, welcome=False) for _ in range(12)]
        time.sleep(2.2)
        self.assertIsNone(s.proc.poll())
        errors = sum("accept:" in line for line in s.log)
        self.assertTrue(1 <= errors <= 5, errors)
        for p in peers:
            p.close()
        time.sleep(1.5)
        self.peer(s)  # accepts again

    def test_signals_shut_down_cleanly_and_port_is_reusable(self):
        for sig in (signal.SIGINT, signal.SIGTERM):
            s = self.start()
            a = self.peer(s)
            self.assertEqual(s.stop(sig), 0)
            a.until("server shutting down")
            self.assertRaises(EOFError, a.line)
        self.start("--port", str(s.port))  # immediate rebind

    def test_client_binary_half_close(self):
        s = self.start()
        a = self.peer(s)
        done = subprocess.run([CLIENT, "127.0.0.1", str(s.port)], input="from-cli\n/who\n",
                              capture_output=True, text=True, timeout=5)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("online:", done.stdout)
        self.assertIn("from-cli", a.until("["))

    def test_bad_arguments_and_errors(self):
        def code(*cmd):
            return subprocess.run(cmd, capture_output=True, timeout=5, input=b"").returncode
        self.assertEqual(code(SERVER, "--port", "70000"), 2)
        self.assertEqual(code(SERVER, "--max-clients", "0"), 2)
        self.assertEqual(code(SERVER, "--port"), 2)
        self.assertEqual(code(CLIENT, "127.0.0.1", "abc"), 2)
        self.assertEqual(code(CLIENT, "127.0.0.1", "1"), 1)
        s = self.start()
        self.assertEqual(code(SERVER, "--port", str(s.port)), 1)  # port in use



class RegressionTests(unittest.TestCase):
    start = ChatTests.start
    peer = ChatTests.peer

    def drain(self, p):
        got = b""
        while chunk := p.sock.recv(65536):
            got += chunk
        return got

    def test_bug001_quit_reply_survives_unread_input(self):
        s = self.start()
        a = self.peer(s)
        a.send("/quit\n" + "x\n" * 20000)
        time.sleep(0.3)
        self.assertIn(b"* bye", self.drain(a))

    def test_bug001_too_long_error_survives_unread_input(self):
        s = self.start()
        a = self.peer(s)
        a.send("y" * 100000)
        time.sleep(0.3)
        self.assertIn(b"ERR line too long", self.drain(a))

    def test_bug002_burst_does_not_drop_healthy_client(self):
        s = self.start()
        reader = self.peer(s)
        senders = [self.peer(s) for _ in range(60)]
        total = [0]

        def consume(p, count):
            tail = b""
            try:
                while chunk := p.sock.recv(65536):
                    if count:
                        *lines, tail = (tail + chunk).split(b"\n")
                        total[0] += sum(line.endswith(b"] x") for line in lines)
            except OSError:
                pass
        for p in [reader, *senders]:
            threading.Thread(target=consume, args=(p, p is reader), daemon=True).start()
        s.proc.send_signal(signal.SIGSTOP)  # make all input arrive in one poll round
        for p in senders:
            p.send("x\n" * 2000)
        s.proc.send_signal(signal.SIGCONT)
        deadline = time.time() + 15
        while total[0] < 120000 and time.time() < deadline:
            time.sleep(0.1)
        self.assertEqual(total[0], 120000, "".join(x for x in s.log if "dropped" in x)[:300])

    def test_bug003_closed_log_pipe_does_not_kill_server(self):
        proc = subprocess.Popen([SERVER, "--port", "0"], stderr=subprocess.PIPE, text=True)
        self.addCleanup(proc.wait)
        self.addCleanup(proc.kill)
        port = int(re.search(r":(\d+)\s*$", proc.stderr.readline()).group(1))
        proc.stderr.close()
        a = Peer(port)
        self.addCleanup(a.close)
        a.send("/who\n")
        a.until("online:")

    def test_bug004_rename_to_own_nick_is_accepted(self):
        s = self.start()
        a = self.peer(s)
        a.send(f"/nick {a.nick}\n")
        self.assertEqual(a.line(), f"* you are now {a.nick}")


if __name__ == "__main__":
    unittest.main()
