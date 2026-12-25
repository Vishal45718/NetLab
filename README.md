# NetLab: Linux Network Toolkit (C++17)

A 7-phase Linux systems & networking toolkit built from scratch in **C++17** on POSIX sockets (`poll()`, `SOCK_STREAM`, `SOCK_DGRAM`, `SOCK_RAW` ICMP), with zero external runtime dependencies.

## Architecture Overview

```
apps/
  tcp/    -> netlab-chat-server, netlab-chat-client       (Phase 1: poll() TCP Chat)
  udp/    -> netlab-udp-echo-*, netlab-udp-chat-*         (Phase 2: UDP Echo & Chat)
  http/   -> netlab-http-server                           (Phase 3: HTTP/1.1 Server)
  dns/    -> netlab-dns                                   (Phase 4: DNS Resolver)
  diag/   -> netlab (subnet, ping, trace)                 (Phase 5: Network Diagnostics)
  proxy/  -> netlab-reverse-proxy                         (Phase 7: Reverse Proxy & LB)
protocols/
  chat/, http/, dns/, diag/, rftp/                        (Phase 6: RFTP + Protocol Parsers)
core/
  socket, line_buffer, logger                             (Shared RAII POSIX Socket Layer)
```

## Build & Test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

### Sanitizer Build (ASan + UBSan)

```bash
cmake -S . -B build-san -DNETLAB_SANITIZE=ON
cmake --build build-san -j
ctest --test-dir build-san --output-on-failure
```

## All 7 Phases & CLI Usage

### Phase 1: TCP Multi-Client Chat
```bash
./build/netlab-chat-server            # listens on 127.0.0.1:8080
./build/netlab-chat-client            # /nick <name>, /who, /help, /quit
```

### Phase 2: UDP Communication
```bash
./build/netlab-udp-echo-server 9001
./build/netlab-udp-echo-client 127.0.0.1 9001 "hello"
./build/netlab-udp-chat-server 9002
./build/netlab-udp-chat-client 127.0.0.1 9002 alice
```

### Phase 3: HTTP/1.1 Web Server
```bash
./build/netlab-http-server 8080 apps/http/www
curl -i http://127.0.0.1:8080/
curl -i http://127.0.0.1:8080/api/health
curl -i -X POST -d "hello-http" http://127.0.0.1:8080/api/echo
```

### Phase 4: DNS Client/Resolver
```bash
./build/netlab-dns example.com --type A --server 8.8.8.8
./build/netlab-dns example.com --type AAAA --server 8.8.8.8
```

### Phase 5: Network Diagnostics Toolkit
```bash
./build/netlab subnet 192.168.1.10/24
sudo ./build/netlab ping 127.0.0.1          # requires CAP_NET_RAW or sudo
sudo ./build/netlab trace example.com       # requires CAP_NET_RAW or sudo
```

### Phase 6: Reliable File Transfer Protocol (RFTP)
- Explicit 11-byte wire-format header, FNV-1a 32-bit checksums, Stop-and-Wait, Go-Back-N sliding window, AIMD congestion control, and deterministic loss/duplication/reordering simulation (`protocols/rftp/`).

### Phase 7: HTTP Reverse Proxy & Load Balancer
```bash
./build/netlab-http-server 9101 apps/http/www &
./build/netlab-http-server 9102 apps/http/www &
./build/netlab-http-server 9103 apps/http/www &
./build/netlab-reverse-proxy 8080 127.0.0.1:9101 127.0.0.1:9102 127.0.0.1:9103
curl http://127.0.0.1:8080/proxy/metrics
```

## Benchmarks
- `python3 benchmarks/chat_bench.py --port 8080 --clients 50 --messages 500`
- `python3 benchmarks/proxy_bench.py --bin-dir build --count 300 --warmup 30 --runs 3 --workers 8`
- `python3 benchmarks/udp_vs_tcp_bench.py --bin-dir build --count 500 --size 64 --warmup 50 --runs 3`
  - Compares two equivalent C++ echo servers (`netlab-udp-echo-server` vs `netlab-tcp-echo-server`).
  - TCP connection setup (3-way handshake) is measured and reported separately from steady-state message RTT and throughput.

## Known Limitations
- **No TLS/Authentication:** All servers use plaintext TCP/UDP and bind to loopback by default; use `--host 0.0.0.0` only on trusted networks.
- **HTTP/1.1 Subset:** `Transfer-Encoding: chunked` is rejected (`400 Bad Request`); static files are capped at 4 MiB.
- **RFTP:** In-memory/simulated channel (`FaultProfile`) rather than a standalone UDP file-transfer daemon.
- **ICMP Diagnostics:** `ping` and `trace` require `CAP_NET_RAW` or `sudo` on Linux.
