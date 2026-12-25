# Future-phase roadmap

Subtask checklists are in [tasks.md](tasks.md).

| Phase | Goal | Builds on | Exit criterion |
|---|---|---|---|
| 2 UDP | Chat, broadcast/unicast, latency and loss measurement | logger, `Socket` | Loss measured under `tc netem` |
| 3 HTTP/1.1 | GET/POST, static files, concurrency | listener, event loop pattern | Passes curl tests; path traversal rejected |
| 4 DNS | Query builder and response parser | UDP from Phase 2 | Matches `dig` for A records; malformed packets handled |
| 5 Diagnostics | ping, trace, subnet, dns CLI | Phase 4 | Raw-socket privileges documented |
| 6 Reliable UDP | Sequence numbers, ACKs, window, congestion control | Phase 2 | Checksummed file arrives intact under loss |
| 7 Proxy and benchmarks | Round-robin proxy, epoll comparison | Phase 3 | Throughput and p99 report |

Target from the original plan: about six weeks, including a final week of testing and polish. These are targets, not deadlines.
