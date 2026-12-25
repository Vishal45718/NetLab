# Code file reference

| File | Responsibility and key contents |
|---|---|
| `core/include/netlab/socket.hpp` | Declares `Socket` RAII class and TCP helpers |
| `core/src/socket.cpp` | Address resolution, listen, connect, non-blocking flag, port parsing |
| `core/include/netlab/logger.hpp` | Declares log levels and `log` |
| `core/src/logger.cpp` | UTC-timestamped output to stderr with a level threshold |
| `core/include/netlab/line_buffer.hpp` | Declares `LineBuffer` |
| `core/src/line_buffer.cpp` | Line extraction, CRLF handling, length limit |
| `protocols/chat/protocol.hpp` | Declares `Command`, `parseCommand`, `isValidNick`, `sanitize` |
| `protocols/chat/protocol.cpp` | Implements the chat protocol rules; no I/O |
| `apps/tcp/chat_server.hpp` | Declares `ServerConfig`, `ChatServer` and per-client state |
| `apps/tcp/chat_server.cpp` | Event loop: `acceptClients`, `readClient`, `discardInput`, `writeClient`, `handleLine`, `send`, `broadcast`, `leave` (graceful), `drop` (immediate), `reap`, `shutdownAll` |
| `apps/tcp/server_main.cpp` | Server arguments, signal handlers, top-level error handling |
| `apps/tcp/client_main.cpp` | Client arguments and `relay` loop between terminal and socket |
| `tests/unit/test_core.cpp` | 7 GoogleTest cases: framing, parsing, nicknames, sanitizing, ports, loopback connect |
| `tests/integration/test_chat.py` | 16 end-to-end tests of the real binaries, including 5 regression tests |
| `benchmarks/chat_bench.py` | Fan-out latency and delivery rate against a running server |
| `tools/progress.py` | Computes completion percentages from `docs/tasks.md` |
| `CMakeLists.txt` | Libraries, executables, tests, sanitizer option |
| `.github/workflows/ci.yml` | Build and test, with and without sanitizers |
| `.gitignore`, `LICENSE`, `README.md` | Ignore rules, MIT license (add your name), entry point |
