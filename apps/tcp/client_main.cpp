#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "netlab/socket.hpp"

namespace {

// Relays stdin -> server and server -> stdout until the server closes.
int relay(int fd) {
    std::string pending;
    std::string greeting;  // first bytes from the server, to detect a refusal
    const std::string refusal = "ERR server full\n";
    bool inputOpen = true;
    bool writeShut = false;
    char buffer[4096];
    while (true) {
        if (!inputOpen && pending.empty() && !writeShut) {
            shutdown(fd, SHUT_WR);  // half-close: send FIN but keep receiving
            writeShut = true;
        }
        pollfd fds[2] = {
            {inputOpen && pending.size() < 65536 ? STDIN_FILENO : -1, POLLIN, 0},
            {fd, static_cast<short>(POLLIN | (pending.empty() ? 0 : POLLOUT)), 0}};
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t n = recv(fd, buffer, sizeof buffer, 0);
            if (n == 0) {
                std::cerr << "disconnected\n";
                return greeting == refusal ? 1 : 0;
            }
            if (n < 0) {
                if (errno != EAGAIN && errno != EINTR) break;
            } else {
                if (greeting.size() < refusal.size())
                    greeting.append(buffer, std::min<std::size_t>(n, refusal.size() - greeting.size()));
                std::cout.write(buffer, n);
                std::cout.flush();
                if (!std::cout) return 1;
            }
        }
        if (fds[1].revents & POLLOUT) {
            const ssize_t n = send(fd, pending.data(), pending.size(), MSG_NOSIGNAL);
            if (n >= 0)
                pending.erase(0, static_cast<std::size_t>(n));
            else if (errno == EPIPE || errno == ECONNRESET)
                pending.clear(), inputOpen = false;  // still read what the server sent
            else if (errno != EAGAIN && errno != EINTR)
                break;
        }
        if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            const ssize_t n = read(STDIN_FILENO, buffer, sizeof buffer);
            if (n > 0)
                pending.append(buffer, static_cast<std::size_t>(n));
            else if (n == 0 || errno != EINTR)
                inputOpen = false;
        }
    }
    std::cerr << "connection error: " << std::strerror(errno) << '\n';
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
    std::uint16_t port = 8080;
    if (argc > 3 || host == "--help" ||
        (argc > 2 && (!netlab::parsePort(argv[2], port) || port == 0))) {
        std::cerr << "usage: netlab-chat-client [HOST] [PORT]\n";
        return host == "--help" ? 0 : 2;
    }
    try {
        const netlab::Socket sock = netlab::connectTcp(host, port);
        netlab::setNonBlocking(sock.fd());
        return relay(sock.fd());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
