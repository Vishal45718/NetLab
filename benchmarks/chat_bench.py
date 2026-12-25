#!/usr/bin/env python3
"""Fan-out latency benchmark against an already running chat server (stdlib only).

One client sends a message and waits until every other client has received it.
Reported latency is the time to the LAST delivery, one message in flight at a time.
"""
import argparse, selectors, socket, time


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--clients", type=int, default=50)
    ap.add_argument("--messages", type=int, default=500)
    args = ap.parse_args()
    if args.clients < 2 or args.messages < 1:
        ap.error("need at least 2 clients and 1 message")

    def join():
        s = socket.create_connection((args.host, args.port), timeout=5)
        # connect() can return before the server accepts, so wait for the welcome line.
        greeting = b""
        while b"welcome" not in greeting:
            chunk = s.recv(4096)
            if not chunk or b"ERR" in chunk:
                raise SystemExit("server refused the connection (check --max-clients)")
            greeting += chunk
        return s

    socks = [join() for _ in range(args.clients)]
    sel = selectors.DefaultSelector()
    pending = {s: b"" for s in socks}
    for s in socks:
        sel.register(s, selectors.EVENT_READ)

    def wait_for(marker, targets):
        waiting = set(targets)
        while waiting:
            events = sel.select(timeout=5)
            if not events:
                raise SystemExit("timed out: is the server full or stopped?")
            for key, _ in events:
                s = key.fileobj
                data = s.recv(65536)
                if not data:
                    raise SystemExit("server closed a connection (check --max-clients)")
                pending[s] += data
                if marker in pending[s]:
                    waiting.discard(s)
                pending[s] = pending[s][-256:]

    sender, receivers = socks[0], socks[1:]
    sender.sendall(b"ready\n")
    wait_for(b"ready\n", receivers)
    latencies = []
    started = time.perf_counter()
    for i in range(args.messages):
        marker = f"msg-{i}\n".encode()
        t0 = time.perf_counter()
        sender.sendall(marker)
        wait_for(marker, receivers)
        latencies.append((time.perf_counter() - t0) * 1000)
    elapsed = time.perf_counter() - started
    latencies.sort()
    mean = sum(latencies) / len(latencies)
    p99 = latencies[min(len(latencies) - 1, int(len(latencies) * 0.99))]
    print(f"clients={args.clients} messages={args.messages} mean_ms={mean:.3f} "
          f"p99_ms={p99:.3f} deliveries_per_s={args.messages * len(receivers) / elapsed:.0f}")
    for s in socks:
        s.close()


if __name__ == "__main__":
    main()
