#include "netlab/socket.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <host> <port> [name]\n";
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

        auto sendMsg = [&](const std::string& msg) {
            const ssize_t sent = ::sendto(sock.fd(), msg.data(), msg.size(), 0,
                                          reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
            if (sent < 0) {
                std::cerr << "sendto failed: " << std::strerror(errno) << "\n";
                return false;
            }
            return true;
        };

        if (argc >= 4) {
            sendMsg(std::string("JOIN ") + argv[3]);
        }

        std::array<pollfd, 2> pfds{{
            {STDIN_FILENO, POLLIN, 0},
            {sock.fd(), POLLIN, 0},
        }};
        std::array<char, 2048> buf{};

        while (true) {
            const int ready = ::poll(pfds.data(), pfds.size(), -1);
            if (ready < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (pfds[0].revents & POLLIN) {
                std::string line;
                if (!std::getline(std::cin, line)) {
                    sendMsg("LEAVE");
                    break;
                }
                if (!line.empty() && !sendMsg(line)) break;
            }
            if (pfds[1].revents & POLLIN) {
                sockaddr_in from{};
                socklen_t fromLen = sizeof(from);
                const ssize_t n = ::recvfrom(sock.fd(), buf.data(), buf.size(), 0,
                                             reinterpret_cast<sockaddr*>(&from), &fromLen);
                if (n > 0) {
                    std::cout << std::string(buf.data(), static_cast<std::size_t>(n)) << "\n" << std::flush;
                }
            }
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
