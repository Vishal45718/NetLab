# Changelog

## 1.0.0 (2026-12-25) — NetLab v1.0.0: Linux Networking Toolkit
### Added
- Bounded 8-worker thread pool and background health-check thread in `ReverseProxy` (eliminates detached-thread use-after-free and accept-loop stalls).
- `Content-Length` backend response framing and 4 MiB response size cap in `ReverseProxy`.
- Max client limit (`256`), 10s idle timeout (slowloris protection), 4 MiB static-file cap, and JSON escaping in `/api/echo` for `HttpServer`.
- Header-smuggling protection in `parseHttpRequest()` (rejects conflicting `Content-Length` / `Transfer-Encoding` and duplicate conflicting `Content-Length`).
- `PacketType` validation, `chunkSize` bounds, and max-retransmission guards in RFTP.
- `ip->ihl >= 5` validation, `sendto()` error check, and reply-ID matching in ICMP diagnostics.
- Max client limit (`256`) and name sanitization in `UdpChatServer`.
- Deterministic unit & integration tests covering all 7 phases and malformed inputs.
- GitHub Actions CI workflow (Debug + ASan/UBSan + TSan).
- Warmup and multi-trial `mean ± stdev` reporting in benchmarks.

## 0.1.0 (2026-12-25)
### Added
- Initial 7-phase implementation: TCP chat, UDP echo/chat, HTTP/1.1 server, DNS resolver, ICMP/subnet diagnostics, RFTP simulator, and HTTP reverse proxy.
