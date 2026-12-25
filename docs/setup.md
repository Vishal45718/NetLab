# Setup

## Requirements
Linux, a C++17 compiler, CMake 3.16+, Python 3.8+ (integration tests and benchmark). GoogleTest is needed for unit tests; without it CMake warns and skips them.

```bash
# Arch Linux (not tested on Arch yet)
sudo pacman -S --needed base-devel cmake gtest python tcpdump wireshark-qt
# Ubuntu 24.04 (tested)
sudo apt install g++ cmake libgtest-dev python3 tcpdump
```

## Build and test
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```
Sanitizer build: `cmake -S . -B build-asan -DNETLAB_SANITIZE=ON`, then build and test the same way.

## Run
| Program | Arguments (defaults) |
|---|---|
| `netlab-chat-server` | `--host 127.0.0.1 --port 8080 --max-clients 100 --debug --help` (port 0 picks a free port) |
| `netlab-chat-client` | `[HOST] [PORT]` (127.0.0.1 8080) |

Stop the server with Ctrl+C. Logs go to stderr. `--debug` lowers the log threshold; Phase 1 emits no debug messages yet.

## Benchmark
```bash
./build/netlab-chat-server --max-clients 1000 2>server.log &
python3 benchmarks/chat_bench.py --clients 100 --messages 500
```

## Inspect packets
```bash
sudo tcpdump -i lo -nn tcp port 8080
```
In Wireshark, capture on `lo` with the filter `tcp.port == 8080`. Look for SYN, SYN-ACK, ACK when a client connects and FIN/ACK when it leaves. tcpdump may label port 8080 traffic "HTTP"; that is a guess from the port number.
