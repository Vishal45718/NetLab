#include "netlab/logger.hpp"
#include "netlab/socket.hpp"

#include <arpa/inet.h>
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
    std::uint16_t port = 9001;
    if (argc >= 2 && !netlab::parsePort(argv[1], port)) {
        std::cerr << "Usage: " << argv[0] << " [port] [host]\n";
        return 1;
    }
    if (argc >= 3) host = argv[2];

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    try {
        netlab::Socket sock = netlab::bindUdp(host, port);
        const std::uint16_t boundPort = netlab::localPort(sock.fd());
        netlab::log(netlab::LogLevel::Info, "UDP echo server listening on " + host + ":" + std::to_string(boundPort));

        std::array<char, 2048> buf{};
        pollfd pfd{sock.fd(), POLLIN, 0};

        while (!g_stop) {
            const int ready = ::poll(&pfd, 1, 200);
            if (ready < 0) {
                if (errno == EINTR) continue;
                throw std::runtime_error("poll failed: " + std::string(std::strerror(errno)));
            }
            if (ready == 0) continue;

            sockaddr_in peer{};
            socklen_t peerLen = sizeof(peer);
            const ssize_t n = ::recvfrom(sock.fd(), buf.data(), buf.size(), 0,
                                         reinterpret_cast<sockaddr*>(&peer), &peerLen);
            if (n < 0) {
                if (errno == EINTR) continue;
                netlab::log(netlab::LogLevel::Warn, std::string("recvfrom failed: ") + std::strerror(errno));
                continue;
            }

            netlab::log(netlab::LogLevel::Info,
                        "Echoing " + std::to_string(n) + " bytes from " + netlab::formatEndpoint(peer));
            const ssize_t sent = ::sendto(sock.fd(), buf.data(), static_cast<std::size_t>(n), 0,
                                          reinterpret_cast<const sockaddr*>(&peer), peerLen);
            if (sent < 0) {
                netlab::log(netlab::LogLevel::Warn, std::string("sendto failed: ") + std::strerror(errno));
            }
        }
    } catch (const std::exception& ex) {
        netlab::log(netlab::LogLevel::Error, ex.what());
        return 1;
    }
    return 0;
}
