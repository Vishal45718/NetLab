# Bug tracker

All were found during Phase 1 testing. BUG-001 to BUG-004 were reproduced by failing tests before the fix.

| ID | Severity | Bug | Cause | Fix | Regression check | Status |
|---|---|---|---|---|---|---|
| BUG-001 | High | `* bye` or `ERR line too long` lost, peer gets connection reset | `close()` with unread input sends RST | Flush, half-close, drain until FIN | two `test_bug001_*` | Fixed |
| BUG-002 | High | Healthy clients dropped during a traffic burst | Queue limit checked without first trying to send | Flush before judging a client slow | `test_bug002_*` | Fixed |
| BUG-003 | Medium | Server killed when its log pipe closed | `SIGPIPE` not ignored | Ignore `SIGPIPE` | `test_bug003_*` | Fixed |
| BUG-004 | Low | `/nick` with your own name said "in use" | Uniqueness check included the caller | Exclude the caller | `test_bug004_*` | Fixed |
| BUG-005 | Low | Benchmark timed out | Sent before server had accepted all connections | Wait for each welcome | benchmark run at 10-500 clients | Fixed |
| BUG-006 | Low | Client exited 0 when refused as server full | Any server close counted as success | Exit 1 after the refusal line | `test_server_full` | Fixed |

## Reporting a new bug
ID, severity, steps to reproduce, expected, actual, server log, commit. Add a failing test before fixing.
