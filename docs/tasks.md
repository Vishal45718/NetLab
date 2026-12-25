# Task tracker

Marks: `[x]` done, `[~]` partially done, `[ ]` pending, `[!]` blocked. After editing, run `python3 tools/progress.py` and replace the summary table.

## Summary
| Module / phase | Done | Partial | Pending | Blocked | Complete |
|---|---|---|---|---|---|
| Core library | 4 | 0 | 0 | 0 | 100.0% |
| Chat server | 7 | 0 | 0 | 0 | 100.0% |
| Chat client | 3 | 0 | 0 | 0 | 100.0% |
| Build and tests | 5 | 1 | 0 | 0 | 91.7% |
| Verification and publishing | 2 | 0 | 1 | 3 | 33.3% |
| **Phase 1: TCP chat** | 21 | 1 | 1 | 3 | 82.7% |
| **Phase 2: UDP** | 0 | 0 | 4 | 0 | 0.0% |
| **Phase 3: HTTP server** | 0 | 0 | 5 | 0 | 0.0% |
| **Phase 4: DNS resolver** | 0 | 0 | 4 | 0 | 0.0% |
| **Phase 5: Diagnostics** | 0 | 0 | 4 | 0 | 0.0% |
| **Phase 6: Reliable UDP** | 0 | 0 | 5 | 0 | 0.0% |
| **Phase 7: Proxy and benchmarking** | 0 | 0 | 4 | 0 | 0.0% |

**Overall project: 11.8%**

## Phase 1: TCP chat
### Core library
- [x] RAII socket, listen and connect helpers
- [x] Logging
- [x] Message framing with length limit
- [x] Input validation and error reporting

### Chat server
- [x] Listen on port 8080
- [x] Multiple simultaneous clients
- [x] Broadcast
- [x] Commands and nicknames
- [x] Graceful disconnect and shutdown
- [x] Socket error handling
- [x] Client, message and queue limits

### Chat client
- [x] Connect and relay
- [x] Half-close on end of input
- [x] Non-zero exit when the server refuses the client

### Build and tests
- [x] CMake build
- [x] Unit tests
- [x] Integration and regression tests
- [x] Sanitizer runs
- [x] Benchmark script
- [~] CI workflow (written, never run on GitHub)

### Verification and publishing
- [x] Documentation
- [x] Packet inspection with tcpdump
- [!] Wireshark GUI inspection (needs a desktop)
- [!] Build on Arch Linux (needs your machine)
- [!] Push to GitHub (needs your account)
- [ ] You can explain the TCP lifecycle without notes (plan's gate for Phase 2)

## Phase 2: UDP
### UDP
- [ ] UDP chat
- [ ] Broadcast and unicast experiments
- [ ] TCP vs UDP comparison
- [ ] Latency and loss measurement

## Phase 3: HTTP server
### HTTP
- [ ] Request and header parsing
- [ ] GET and POST
- [ ] Static HTML, CSS, JSON
- [ ] Concurrent clients
- [ ] Input validation and tests

## Phase 4: DNS resolver
### DNS
- [ ] Query construction
- [ ] Response parsing
- [ ] Timeouts and errors
- [ ] Tests with malformed packets

## Phase 5: Diagnostics
### Diagnostics
- [ ] ping
- [ ] trace
- [ ] subnet calculator
- [ ] dns subcommand

## Phase 6: Reliable UDP
### Reliable UDP
- [ ] Sequence numbers and ACKs
- [ ] Timeouts and retransmission
- [ ] Sliding window
- [ ] Congestion control
- [ ] File transfer tests under loss

## Phase 7: Proxy and benchmarking
### Proxy
- [ ] Request forwarding
- [ ] Round-robin balancing
- [ ] Throughput and latency report
- [ ] Sequential vs concurrent comparison
