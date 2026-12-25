# Testing report (25 December 2026)

Environment: Ubuntu 24.04 container, kernel 6.18, GCC 13.3, CMake 4.5.1, 1 CPU, 3.9 GiB RAM, loopback only.

| Check | Result |
|---|---|
| Unit tests | 7/7 pass |
| Integration tests | 16/16 pass |
| Release suite repeated 10 times | 10/10 pass (before the final client exit-code change) |
| Final code, release and sanitizer builds | 3/3 each pass |
| ASan + UBSan suite, before the final change | 3/3 pass, plus 1 more with server exit codes asserted |
| Clean Debug build | 0 warnings, all tests pass |
| tcpdump on loopback | SYN/SYN-ACK/ACK, data, FIN from both sides observed |

## History
The first version passed its initial 7 unit and 11 integration tests. Five regression tests added after code review then all failed, exposing BUG-001 to BUG-004. After the fixes one run still failed because the burst test miscounted messages split across `recv` calls; the test was corrected.

## Benchmark (second run of two)
| Clients | Mean ms | p99 ms | Deliveries/s |
|---|---|---|---|
| 10 | 0.071 | 0.104 | 125,111 |
| 50 | 0.311 | 0.397 | 157,125 |
| 100 | 0.530 | 0.748 | 186,576 |
| 500 | 2.617 | 3.914 | 190,537 |

Server peak memory (VmHWM) was about 6.8 MB. These are loopback figures with one message in flight, and a Python load generator sharing one CPU. They are not capacity limits. Re-measure on your machine before quoting them on a resume. CPU usage was not measured.

## Not tested
Arch Linux, Clang, a real network between two hosts, packet loss or delay, long-duration runs, Wireshark GUI, the GitHub Actions workflow.
