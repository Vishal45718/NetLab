#include "netlab/socket.hpp"

#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <host> <port> [message]\n";
        return 1;
    }
    const std::string host = argv[1];
    std::uint16_t port = 0;
    if (!netlab::parsePort(argv[2], port) || port == 0) {
        std::cerr << "Invalid port: " << argv[2] << "\n";
        return 1;
    }

    try {
        netlab::Socket sock = netlab::createUdpSocket();
        const sockaddr_in serverAddr = netlab::resolveIpv4(host, port);

        auto sendAndReceive = [&](const std::string& msg) {
            const ssize_t sent = ::sendto(sock.fd(), msg.data(), msg.size(), 0,
                                          reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
            if (sent < 0) {
                std::cerr << "sendto failed: " << std::strerror(errno) << "\n";
                return false;
            }
            pollfd pfd{sock.fd(), POLLIN, 0};
            const int ready = ::poll(&pfd, 1, 2000);
            if (ready <= 0) {
                std::cerr << "Timeout waiting for UDP echo reply\n";
                return false;
            }
            std::array<char, 2048> buf{};
            sockaddr_in from{};
            socklen_t fromLen = sizeof(from);
            const ssize_t n = ::recvfrom(sock.fd(), buf.data(), buf.size(), 0,
                                         reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n < 0) {
                std::cerr << "recvfrom failed: " << std::strerror(errno) << "\n";
                return false;
            }
            std::cout << std::string(buf.data(), static_cast<std::size_t>(n)) << "\n";
            return true;
        };

        if (argc >= 4) {
            return sendAndReceive(argv[3]) ? 0 : 1;
        }

        std::string line;
        while (std::getline(std::cin, line)) {
            if (!sendAndReceive(line)) return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
