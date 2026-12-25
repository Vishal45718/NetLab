# Implementation details (Phase 1)

**Server setup.** `getaddrinfo` → `socket` → `setsockopt(SO_REUSEADDR)` → `bind` → `listen` → non-blocking.

**Event loop.** `poll()` watches a wake-up pipe, the listener and every client. `POLLOUT` is requested only while data is queued. The timeout is infinite unless a client is closing or accepting is paused. Removal happens after iteration, and accepting happens after client I/O, so a reused descriptor never gets another client's events.

**Framing.** TCP is a byte stream, so one `recv` may hold part of a message or several. `LineBuffer` splits on `\n` and drops a preceding `\r`. An unterminated final line is discarded at disconnect.

**Fairness and backpressure.** One `recv` (up to 4096 bytes) per client per wake-up. Partial sends stay queued. A full queue is flushed once before the client is judged too slow.

**Closing.** Calling `close()` with unread data makes Linux send RST, which can destroy the last reply. A closing client is therefore flushed, half-closed, and drained until its FIN, with a 2 s deadline.

**Signals.** The SIGINT/SIGTERM handler only writes one byte to a pipe (async-signal-safe). `SIGPIPE` is ignored and sends use `MSG_NOSIGNAL`.

**Shutdown.** Stop listening, queue a notice, make one best-effort send per client, `shutdown(SHUT_WR)`, close.

**Accept errors.** On failures such as `EMFILE`, accepting pauses for 1 s so the loop does not spin.

**Client.** It exits 1 on a connection error or a `server full` refusal, 2 on bad arguments, otherwise 0. `poll()` on stdin and the socket with a 64 KiB send buffer threshold. On stdin EOF it half-closes and keeps reading, so `echo hi | netlab-chat-client` still shows replies.
