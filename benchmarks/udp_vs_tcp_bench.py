#!/usr/bin/env python3
"""TCP vs UDP latency, throughput, and packet-loss benchmark for NetLab.

Note: bench_udp_echo measures the C++ netlab-udp-echo-server subprocess, while
bench_tcp_echo measures a minimal in-process Python TCP echo server for
baseline loopback comparison. Both run with explicit warmup before timing.
"""

import argparse
import os
import socket
import statistics
import subprocess
import time
from pathlib import Path


def free_port(sock_type: int) -> int:
    with socket.socket(socket.AF_INET, sock_type) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def percentile(sorted_vals: list[float], pct: float) -> float:
    if not sorted_vals:
        return 0.0
    idx = min(len(sorted_vals) - 1, int(len(sorted_vals) * pct / 100.0))
    return sorted_vals[idx]


def bench_udp_echo(bin_dir: Path, count: int, payload_size: int, warmup: int = 50) -> dict[str, float]:
    port = free_port(socket.SOCK_DGRAM)
    proc = subprocess.Popen(
        [str(bin_dir / "netlab-udp-echo-server"), str(port), "127.0.0.1"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.2)
    payload = b"x" * payload_size
    rtts_ms: list[float] = []
    lost = 0
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as cli:
            cli.settimeout(1.0)
            for _ in range(warmup):
                cli.sendto(payload, ("127.0.0.1", port))
                try:
                    cli.recvfrom(4096)
                except TimeoutError:
                    pass
            t_start = time.perf_counter()
            for _ in range(count):
                t0 = time.perf_counter()
                cli.sendto(payload, ("127.0.0.1", port))
                try:
                    data, _ = cli.recvfrom(4096)
                    if len(data) == payload_size:
                        rtts_ms.append((time.perf_counter() - t0) * 1000.0)
                except TimeoutError:
                    lost += 1
            total_s = time.perf_counter() - t_start
    finally:
        proc.terminate()
        proc.wait(timeout=5)

    rtts_ms.sort()
    return {
        "sent": count,
        "received": len(rtts_ms),
        "lost": lost,
        "loss_pct": (lost / count) * 100.0,
        "throughput_msg_s": len(rtts_ms) / total_s if total_s > 0 else 0.0,
        "avg_ms": statistics.mean(rtts_ms) if rtts_ms else 0.0,
        "p50_ms": percentile(rtts_ms, 50),
        "p95_ms": percentile(rtts_ms, 95),
        "p99_ms": percentile(rtts_ms, 99),
    }


def bench_tcp_echo(count: int, payload_size: int, warmup: int = 50) -> dict[str, float]:
    """Lightweight TCP echo benchmark over loopback for direct comparison."""
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", 0))
    srv.listen(1)
    port = srv.getsockname()[1]

    import threading

    def echo_worker() -> None:
        conn, _ = srv.accept()
        with conn:
            while True:
                data = conn.recv(4096)
                if not data:
                    break
                conn.sendall(data)

    t = threading.Thread(target=echo_worker, daemon=True)
    t.start()

    payload = b"x" * payload_size
    rtts_ms: list[float] = []
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as cli:
        cli.connect(("127.0.0.1", port))
        for _ in range(warmup):
            cli.sendall(payload)
            recvd = 0
            while recvd < payload_size:
                chunk = cli.recv(payload_size - recvd)
                if not chunk:
                    break
                recvd += len(chunk)
        t_start = time.perf_counter()
        for _ in range(count):
            t0 = time.perf_counter()
            cli.sendall(payload)
            recvd = 0
            while recvd < payload_size:
                chunk = cli.recv(payload_size - recvd)
                if not chunk:
                    break
                recvd += len(chunk)
            rtts_ms.append((time.perf_counter() - t0) * 1000.0)
        total_s = time.perf_counter() - t_start
    srv.close()
    t.join(timeout=2)

    rtts_ms.sort()
    return {
        "sent": count,
        "received": len(rtts_ms),
        "lost": 0,
        "loss_pct": 0.0,
        "throughput_msg_s": len(rtts_ms) / total_s if total_s > 0 else 0.0,
        "avg_ms": statistics.mean(rtts_ms) if rtts_ms else 0.0,
        "p50_ms": percentile(rtts_ms, 50),
        "p95_ms": percentile(rtts_ms, 95),
        "p99_ms": percentile(rtts_ms, 99),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="NetLab TCP vs UDP benchmark")
    parser.add_argument("--bin-dir", default=os.environ.get("NETLAB_BIN", "build"))
    parser.add_argument("--count", type=int, default=500)
    parser.add_argument("--size", type=int, default=64)
    parser.add_argument("--warmup", type=int, default=50)
    parser.add_argument("--runs", type=int, default=3)
    args = parser.parse_args()

    bin_dir = Path(args.bin_dir)
    udp_runs = [bench_udp_echo(bin_dir, args.count, args.size, args.warmup) for _ in range(args.runs)]
    tcp_runs = [bench_tcp_echo(args.count, args.size, args.warmup) for _ in range(args.runs)]

    import platform
    print(f"Environment: {platform.platform()}, CPUs={os.cpu_count()}")
    print(f"Benchmark ({args.count} msgs x {args.runs} runs, warmup={args.warmup}, {args.size} bytes):")
    for name, runs in [("UDP (C++ server)", udp_runs), ("TCP (Python baseline)", tcp_runs)]:
        tputs = [r["throughput_msg_s"] for r in runs]
        avgs = [r["avg_ms"] for r in runs]
        t_std = statistics.stdev(tputs) if len(tputs) > 1 else 0.0
        last = runs[-1]
        print(
            f"  {name}: recv={last['received']}/{last['sent']} loss={last['loss_pct']:.2f}% "
            f"throughput={statistics.mean(tputs):.0f}±{t_std:.0f} msg/s "
            f"avg={statistics.mean(avgs):.3f}ms p50={last['p50_ms']:.3f}ms "
            f"p95={last['p95_ms']:.3f}ms p99={last['p99_ms']:.3f}ms"
        )


if __name__ == "__main__":
    main()
