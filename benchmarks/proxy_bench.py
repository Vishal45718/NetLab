#!/usr/bin/env python3
"""Benchmark for NetLab Phase 7 HTTP Reverse Proxy & Load Balancer."""

import argparse
import concurrent.futures
import json
import os
import socket
import statistics
import subprocess
import time
import urllib.request
from pathlib import Path

OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def free_tcp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def percentile(sorted_vals: list[float], pct: float) -> float:
    if not sorted_vals:
        return 0.0
    idx = min(len(sorted_vals) - 1, int(len(sorted_vals) * pct / 100.0))
    return sorted_vals[idx]


def run_load(proxy_port: int, count: int, workers: int) -> tuple[float, list[float], int]:
    latencies_ms: list[float] = []
    errors = 0

    def one(_: int) -> tuple[bool, float]:
        t0 = time.perf_counter()
        try:
            with OPENER.open(f"http://127.0.0.1:{proxy_port}/api/health", timeout=3) as r:
                _ = r.read()
                return (r.status == 200, (time.perf_counter() - t0) * 1000.0)
        except Exception:
            return (False, (time.perf_counter() - t0) * 1000.0)

    t_start = time.perf_counter()
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        for ok, lat in pool.map(one, range(count)):
            if ok:
                latencies_ms.append(lat)
            else:
                errors += 1
    total_s = time.perf_counter() - t_start
    latencies_ms.sort()
    rps = len(latencies_ms) / total_s if total_s > 0 else 0.0
    return rps, latencies_ms, errors


def main() -> None:
    parser = argparse.ArgumentParser(description="NetLab Reverse Proxy benchmark")
    parser.add_argument("--bin-dir", default=os.environ.get("NETLAB_BIN", "build"))
    parser.add_argument("--count", type=int, default=300)
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--workers", type=int, default=8)
    args = parser.parse_args()

    bin_dir = Path(args.bin_dir)
    doc_root = Path(__file__).resolve().parents[1] / "apps" / "http" / "www"
    b_ports = [free_tcp_port() for _ in range(3)]
    backends = [
        subprocess.Popen(
            [str(bin_dir / "netlab-http-server"), str(p), str(doc_root), "127.0.0.1"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        for p in b_ports
    ]
    proxy_port = free_tcp_port()
    proxy = subprocess.Popen(
        [str(bin_dir / "netlab-reverse-proxy"), str(proxy_port)] +
        [f"127.0.0.1:{p}" for p in b_ports],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        time.sleep(0.35)
        if args.warmup > 0:
            run_load(proxy_port, args.warmup, args.workers)
        rps_runs = []
        for _ in range(args.runs):
            rps, lats, errs = run_load(proxy_port, args.count, args.workers)
            rps_runs.append(rps)
        rps = statistics.mean(rps_runs)
        rps_std = statistics.stdev(rps_runs) if len(rps_runs) > 1 else 0.0
        with OPENER.open(f"http://127.0.0.1:{proxy_port}/proxy/metrics", timeout=3) as r:
            m1 = json.loads(r.read().decode())

        print(
            f"3-Backend Healthy ({args.count} reqs x {args.runs} runs, {args.workers} workers, warmup={args.warmup}): "
            f"RPS={rps:.1f}±{rps_std:.1f} errs={errs} avg={statistics.mean(lats):.2f}ms "
            f"p95={percentile(lats, 95):.2f}ms p99={percentile(lats, 99):.2f}ms"
        )
        print("  Distribution:", [b["requests"] for b in m1["backends"]])

        # Kill 1 backend and re-measure
        backends[0].terminate()
        backends[0].wait(timeout=5)
        rps2, lats2, errs2 = run_load(proxy_port, args.count, args.workers)
        with OPENER.open(f"http://127.0.0.1:{proxy_port}/proxy/metrics", timeout=3) as r:
            m2 = json.loads(r.read().decode())

        print(
            f"2-Backend Failover ({args.count} reqs, {args.workers} workers): "
            f"RPS={rps2:.1f} errs={errs2} avg={statistics.mean(lats2):.2f}ms "
            f"p95={percentile(lats2, 95):.2f}ms p99={percentile(lats2, 99):.2f}ms"
        )
        print("  Healthy flags:", [b["healthy"] for b in m2["backends"]])
    finally:
        proxy.terminate()
        proxy.wait(timeout=5)
        for b in backends:
            if b.poll() is None:
                b.terminate()
                b.wait(timeout=5)


if __name__ == "__main__":
    main()
