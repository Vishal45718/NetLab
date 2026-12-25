# Known issues and limitations

| ID | Issue |
|---|---|
| KI-01 | No authentication or TLS. Anyone who can reach the port can read and send. |
| KI-02 | IPv4 only. |
| KI-03 | No rate limiting or idle timeout; silent connections can occupy all client slots. |
| KI-04 | UTF-8 encoded C1 control characters are not filtered. |
| KI-05 | Nicknames are case-sensitive (`Bob` and `bob` can coexist). |
| KI-06 | A client rejected as "server full" that is still sending may see a reset instead of the message. |
| KI-07 | Closing a client that has unread data resets the connection; the server logs `WARN ... Connection reset by peer`. Expected, seen after benchmarks. |
| KI-08 | A reader that is briefly stalled during a very large burst can still exceed 256 KiB and be dropped. |
| KI-09 | On shutdown, queued data that does not fit in the kernel buffer is discarded. |
| KI-10 | `poll()` scans all clients on each wake-up, and each broadcast copies the message per client. |
