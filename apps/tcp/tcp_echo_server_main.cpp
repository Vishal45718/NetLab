#include "netlab/logger.hpp"
#include "netlab/socket.hpp"

#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

namespace {
std::atomic<bool> g_stop{false};
void onSignal(int) { g_stop = true; }
}  // namespace

int main(int argc, char* argv[]) {
    std::string host = "0.0.0.0";
    std::uint16_t port = 9000;
    if (argc >= 2 && !netlab::parsePort(argv[1], port)) {
        std::cerr << "Usage: " << argv[0] << " [port] [host]\n";
        return 1;
    }
    if (argc >= 3) host = argv[2];

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    try {
        netlab::Socket listenSock = netlab::listenTcp(host, port);
        const std::uint16_t boundPort = netlab::localPort(listenSock.fd());
        netlab::log(netlab::LogLevel::Info,
                    "TCP echo server listening on " + host + ":" + std::to_string(boundPort));

        std::array<char, 2048> buf{};
        pollfd lpfd{listenSock.fd(), POLLIN, 0};

        while (!g_stop) {
            const int lready = ::poll(&lpfd, 1, 200);
            if (lready < 0) {
                if (errno == EINTR) continue;
                throw std::runtime_error("poll failed: " + std::string(std::strerror(errno)));
            }
            if (lready == 0) continue;

            sockaddr_in peer{};
            socklen_t peerLen = sizeof(peer);
            const int cfd = ::accept4(listenSock.fd(), reinterpret_cast<sockaddr*>(&peer),
                                      &peerLen, SOCK_CLOEXEC);
            if (cfd < 0) {
                if (errno == EINTR) continue;
                netlab::log(netlab::LogLevel::Warn,
                            std::string("accept4 failed: ") + std::strerror(errno));
                continue;
            }
            netlab::Socket clientSock(cfd);
            pollfd cpfd{clientSock.fd(), POLLIN, 0};

            while (!g_stop) {
                const int cready = ::poll(&cpfd, 1, 200);
                if (cready < 0) {
                    if (errno == EINTR) continue;
                    break;
                }
                if (cready == 0) continue;

                const ssize_t n = ::recv(clientSock.fd(), buf.data(), buf.size(), 0);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    break;
                }

                std::size_t off = 0;
                const auto total = static_cast<std::size_t>(n);
                bool sendFailed = false;
                while (off < total) {
                    const ssize_t sent =
                        ::send(clientSock.fd(), buf.data() + off, total - off, MSG_NOSIGNAL);
                    if (sent <= 0) {
                        if (sent < 0 && errno == EINTR) continue;
                        sendFailed = true;
                        break;
                    }
                    off += static_cast<std::size_t>(sent);
                }
                if (sendFailed) break;
            }
        }
    } catch (const std::exception& ex) {
        netlab::log(netlab::LogLevel::Error, ex.what());
        return 1;
    }
    return 0;
}
