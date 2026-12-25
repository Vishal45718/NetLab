# NetLab: Linux Network Toolkit (C++17)

Phase 1 of 7: a TCP multi-client chat server and client on POSIX sockets.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

./build/netlab-chat-server            # terminal 1, listens on 127.0.0.1:8080
./build/netlab-chat-client            # terminals 2 and 3
```

Chat commands: `/nick <name>`, `/who`, `/help`, `/quit`.

**Security:** there is no authentication or encryption. The server binds to loopback by default; use `--host 0.0.0.0` only on a network you trust.

Documentation: [setup](docs/setup.md) · [architecture](docs/architecture.md) · [implementation](docs/implementation.md) · [API and protocol](docs/api.md) · [code files](docs/files.md) · [concepts](docs/concepts.md) · [tasks](docs/tasks.md) · [bugs](docs/bugs.md) · [known issues](docs/known_issues.md) · [testing](docs/testing.md) · [changelog](docs/changelog.md) · [roadmap](docs/roadmap.md)

## Phase 2: UDP Communication
- **UDP Echo:** `./build/netlab-udp-echo-server 9001` and `./build/netlab-udp-echo-client 127.0.0.1 9001 "hello"`
- **UDP Multi-Client Chat:** `./build/netlab-udp-chat-server 9002` and `./build/netlab-udp-chat-client 127.0.0.1 9002 alice`
- **TCP vs UDP Benchmark:** `python3 benchmarks/udp_vs_tcp_bench.py --bin-dir build --count 500 --size 64`

## Phase 3: HTTP/1.1 Web Server
- **Start Server:** `./build/netlab-http-server 8080 apps/http/www`
- **Test with curl:**
  - `curl -i http://127.0.0.1:8080/`
  - `curl -i http://127.0.0.1:8080/api/health`
  - `curl -i -X POST -d "hello-http" http://127.0.0.1:8080/api/echo`

## Phase 4: DNS Client/Resolver
- **Resolve A record:** `./build/netlab-dns example.com --type A --server 8.8.8.8`
- **Resolve AAAA record:** `./build/netlab-dns example.com --type AAAA --server 8.8.8.8`

## Phase 5: Network Diagnostics Toolkit
- **Subnet Calculator:** `./build/netlab subnet 192.168.1.10/24`
- **Ping (requires `CAP_NET_RAW` or `sudo`):** `sudo ./build/netlab ping 127.0.0.1`
- **Traceroute (requires `CAP_NET_RAW` or `sudo`):** `sudo ./build/netlab trace example.com`

## Phase 6: Reliable File Transfer Protocol (RFTP)
- Explicit wire-format serialization, Stop-and-Wait, Go-Back-N sliding window, deterministic loss/duplication/reordering simulation, AIMD congestion control, and FNV-1a integrity verification (`protocols/rftp/`).

## Phase 7: HTTP Reverse Proxy & Load Balancer
- **Start 3 backends + proxy:**
  - `./build/netlab-http-server 9101 apps/http/www &`
  - `./build/netlab-http-server 9102 apps/http/www &`
  - `./build/netlab-http-server 9103 apps/http/www &`
  - `./build/netlab-reverse-proxy 8080 127.0.0.1:9101 127.0.0.1:9102 127.0.0.1:9103`
- **Metrics:** `curl http://127.0.0.1:8080/proxy/metrics`
- **Benchmark:** `python3 benchmarks/proxy_bench.py --bin-dir build --count 150 --workers 8`
