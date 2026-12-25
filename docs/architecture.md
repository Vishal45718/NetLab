# Architecture

```
netlab-chat-client ── TCP ──► netlab-chat-server
  apps/tcp/client_main        apps/tcp/server_main     arguments, signals
          │                   apps/tcp/chat_server     event loop, client state
          │                   protocols/chat           commands, nicknames, sanitizing
          └──────────► core (socket, line_buffer, logger) ◄──┘
                         POSIX sockets / Linux TCP/IP
```
Dependencies point downward only. `core` knows nothing about chat, so later phases can reuse it. The client uses only `core`.

## Concurrency: one thread and poll()
| Option | Trade-off |
|---|---|
| Thread per client | Simple reads, but shared client list needs locks and a slow send can block a broadcaster |
| **poll() + non-blocking sockets (chosen)** | No shared-state races; needs per-client buffers; O(n) scan per wake-up |
| epoll | Scales better with many idle connections; more bookkeeping (candidate for Phase 7) |

## Connection lifecycle
```
accept ──► ACTIVE ──(/quit, FIN from peer, long line)──► CLOSING ──► removed
              │                                            │ flush queue, shutdown(SHUT_WR),
              └──(error, send queue over limit)──► DEAD    │ discard input until peer FIN
                                                           └ or 2 s deadline
```

## Data flow
`recv` → `LineBuffer` → `sanitize` → `parseCommand` → append to each recipient's queue → `send` when `POLLOUT`.

## Limits
| Limit | Value | On breach |
|---|---|---|
| Clients | 100 (configurable) | `ERR server full`, connection closed |
| Message | 1024 bytes | `ERR line too long`, disconnect |
| Send queue per client | 256 KiB | flush attempted, then disconnect |

## Phase 2: UDP Communication

### Architecture
Unlike Phase 1 (TCP), where `accept4()` creates a separate file descriptor per client, Phase 2 uses **one** `SOCK_DGRAM` socket bound to a UDP port:

```
  Client A (127.0.0.1:40001) ──┐
                               ├──► [ Single UDP Socket (fd) ] ──► UdpChatServer
  Client B (127.0.0.1:40002) ──┘       recvfrom() / sendto()         (map: "ip:port" -> UdpClientInfo)
```

- **`netlab-udp-echo-server` / `netlab-udp-echo-client`**: Minimal datagram echo pair demonstrating `socket(AF_INET, SOCK_DGRAM)`, `bind()`, `sendto()`, `recvfrom()`, and datagram boundary preservation.
- **`netlab-udp-chat-server` / `netlab-udp-chat-client`**: Multi-client UDP chat. Clients are registered by their `"ip:port"` endpoint, refreshed on every datagram, and pruned after `clientTimeout` (default 30s) via `pruneExpired()`.
- **`benchmarks/udp_vs_tcp_bench.py`**: Compares TCP vs UDP round-trip latency (`avg`, `p50`, `p95`, `p99`), throughput (`msg/s`), and packet loss.

### Wireshark Capture Instructions
1. Start Wireshark (or `tshark`) on the **Loopback (`lo`)** interface.
2. Apply the display filter:
   - `udp.port == 9001` (echo server) or `udp.port == 9002` (chat server)
3. Observe:
   - **No 3-way handshake** (`SYN`, `SYN-ACK`, `ACK`) before data.
   - **8-byte UDP header** (Source Port, Dest Port, Length, Checksum).
   - **1-to-1 datagram boundaries**: each `sendto()` appears as a single UDP packet.

### Simulating Latency & Packet Loss (`tc netem`)
On Linux, you can inject artificial delay and packet loss on loopback to observe UDP's lack of retransmission:
```bash
sudo tc qdisc add dev lo root netem delay 20ms loss 5%
python3 benchmarks/udp_vs_tcp_bench.py --bin-dir build --count 200 --size 64
sudo tc qdisc del dev lo root
```

## Phase 3: HTTP/1.1 Web Server

### Architecture
```
  Browser / curl ──► TCP 3-way handshake ──► listenSock_ (accept4 non-blocking)
                                                  │
                                                  ▼
                                            poll() event loop
                                            ├── POLLIN  ──► recv() into inBuf ──► parseHttpRequest()
                                            │                                        │
                                            │                                   routeRequest()
                                            │                                        │
                                            └── POLLOUT ◄── serialize() into outBuf ◄┘
```

### Raw HTTP/1.1 Examples

**GET Request:**
```http
GET /api/health HTTP/1.1
Host: 127.0.0.1:8080
User-Agent: curl/8.0
Accept: */*

```

**GET Response:**
```http
HTTP/1.1 200 OK
Content-Type: application/json; charset=utf-8
Server: NetLab-HTTP/1.1
Content-Length: 41

{"status":"ok","server":"NetLab-HTTP/1.1"}
```

**POST Request:**
```http
POST /api/echo HTTP/1.1
Host: 127.0.0.1:8080
Content-Length: 10

hello-http
```

## Phase 4: DNS Client/Resolver

### DNS Packet Structure (12-Byte Header + Sections)
```
+-----------------------------------+
| ID (16 bits) | Flags (16 bits)    |  <- 12-byte Header
| QDCOUNT      | ANCOUNT            |
| NSCOUNT      | ARCOUNT            |
+-----------------------------------+
| Question: QNAME + QTYPE + QCLASS  |  <- e.g. 07example03com00, A(1), IN(1)
+-----------------------------------+
| Answer:   NAME (or 0xC0 ptr)      |  <- 0xC00C points back to offset 12
|           TYPE | CLASS | TTL      |
|           RDLENGTH | RDATA        |  <- 4 bytes for A, 16 bytes for AAAA
+-----------------------------------+
```

### Wireshark Capture Instructions
- Filter: `udp.port == 53`
- Run `./build/netlab-dns example.com --type A` and inspect the **Domain Name System (query)** and **(response)** trees in Wireshark to verify Transaction ID, `RD=1`, `0xC00C` name compression, and `A`/`AAAA` RDATA.

## Phase 5: Network Diagnostics Toolkit

### How `ping` and `traceroute` Work Internally
- **`ping` (`netlab ping <host>`):** Opens a raw ICMP socket (`AF_INET, SOCK_RAW, IPPROTO_ICMP`), sends an **ICMP Echo Request** (`type=8, code=0`) with `id = pid` and `sequence = 1..N`, and measures the Round-Trip Time (RTT) until the matching **ICMP Echo Reply** (`type=0`) arrives.
- **`traceroute` (`netlab trace <host>`):** Sends ICMP Echo Requests with `setsockopt(IPPROTO_IP, IP_TTL, ttl)` starting at `ttl = 1, 2, ...`. Each router decrements `TTL` by 1; when `TTL` reaches `0`, that router drops the packet and replies with **ICMP Time Exceeded** (`type=11`), revealing its IP address. When the destination is reached, it replies with **ICMP Echo Reply** (`type=0`).

## Phase 6: Reliable File Transfer Protocol (RFTP) over UDP

### Wire Format (11-Byte Explicit Header — No Raw Struct Casting)
```
+----------+---------------+---------------+-----------------+------------------+
| Type (1) | Seq (4, BE)   | Len (2, BE)   | Checksum (4,BE) | Payload (0..1400)|
+----------+---------------+---------------+-----------------+------------------+
```
- **Stop-and-Wait:** Sends 1 packet, waits for `ACK(seq)`, retransmits on loss.
- **Go-Back-N Sliding Window + AIMD:** Sends up to `cwnd` packets; receiver accepts only in-order `expectedSeq`. On loss/reordering, sender retransmits from `base` and halves `cwnd` (Multiplicative Decrease); on full-window ACK, `cwnd += 1` (Additive Increase).
- **Educational vs Production TCP:** Unlike production TCP, RFTP uses packet-level sequence numbers (instead of byte-stream offsets), fixed-step AIMD without slow-start/fast-recovery, and an explicit 32-bit FNV-1a checksum.

## Phase 7: HTTP Reverse Proxy & Load Balancer

### Architecture
```
  Clients ──► ReverseProxy (0.0.0.0:8080)
                 ├── Round-Robin Scheduler (selectNextHealthyBackend)
                 ├── Periodic Health Checker (GET /api/health every 2s)
                 ├── /proxy/metrics (JSON)
                 └── Backends:
                       ├── 127.0.0.1:9101 (netlab-http-server)
                       ├── 127.0.0.1:9102 (netlab-http-server)
                       └── 127.0.0.1:9103 (netlab-http-server)
```
