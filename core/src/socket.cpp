#include "netlab/socket.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <memory>
#include <stdexcept>
#include <system_error>

namespace netlab {
namespace {

[[noreturn]] void fail(const std::string& what, int err = errno) {
    throw std::system_error(err, std::generic_category(), what);
}

using AddrList = std::unique_ptr<addrinfo, decltype(&freeaddrinfo)>;

AddrList resolve(const std::string& host, std::uint16_t port, int socktype, int flags) {
    addrinfo hints{};
    hints.ai_family = AF_INET;  // IPv4 only
    hints.ai_socktype = socktype;
    hints.ai_flags = flags;
    addrinfo* result = nullptr;
    const int rc = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &result);
    if (rc != 0) throw std::runtime_error("cannot resolve " + host + ": " + gai_strerror(rc));
    return AddrList(result, &freeaddrinfo);
}

}  // namespace

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        reset();
        fd_ = other.release();
    }
    return *this;
}

int Socket::release() {
    const int fd = fd_;
    fd_ = -1;
    return fd;
}

void Socket::reset() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

void setNonBlocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) fail("fcntl");
}

Socket listenTcp(const std::string& host, std::uint16_t port, int backlog) {
    const AddrList addr = resolve(host, port, SOCK_STREAM, AI_PASSIVE);
    Socket sock(::socket(addr->ai_family, addr->ai_socktype | SOCK_CLOEXEC, addr->ai_protocol));
    if (!sock.valid()) fail("socket");
    const int yes = 1;  // allow an immediate restart while old connections sit in TIME_WAIT
    if (setsockopt(sock.fd(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0) fail("setsockopt");
    if (bind(sock.fd(), addr->ai_addr, addr->ai_addrlen) < 0) fail("bind");
    if (listen(sock.fd(), backlog) < 0) fail("listen");
    return sock;
}

Socket connectTcp(const std::string& host, std::uint16_t port) {
    const AddrList list = resolve(host, port, SOCK_STREAM, 0);
    int lastError = 0;
    for (const addrinfo* a = list.get(); a != nullptr; a = a->ai_next) {
        Socket sock(::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol));
        if (!sock.valid()) {
            lastError = errno;
            continue;
        }
        if (connect(sock.fd(), a->ai_addr, a->ai_addrlen) == 0) return sock;
        lastError = errno;
    }
    fail("connect", lastError);
}

Socket bindUdp(const std::string& host, std::uint16_t port) {
    const AddrList addr = resolve(host, port, SOCK_DGRAM, AI_PASSIVE);
    Socket sock(::socket(addr->ai_family, addr->ai_socktype | SOCK_CLOEXEC, addr->ai_protocol));
    if (!sock.valid()) fail("socket");
    const int yes = 1;
    if (setsockopt(sock.fd(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0) fail("setsockopt");
    if (bind(sock.fd(), addr->ai_addr, addr->ai_addrlen) < 0) fail("bind");
    return sock;
}

Socket createUdpSocket() {
    Socket sock(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!sock.valid()) fail("socket");
    return sock;
}

sockaddr_in resolveIpv4(const std::string& host, std::uint16_t port) {
    const AddrList list = resolve(host, port, SOCK_DGRAM, 0);
    sockaddr_in out{};
    const auto* in = reinterpret_cast<const sockaddr_in*>(list->ai_addr);
    out = *in;
    return out;
}

std::string formatEndpoint(const sockaddr_in& addr) {
    char ip[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip)) fail("inet_ntop");
    return std::string(ip) + ":" + std::to_string(ntohs(addr.sin_port));
}

std::uint16_t localPort(int fd) {
    sockaddr_in addr{};
    socklen_t len = sizeof addr;
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) < 0) fail("getsockname");
    return ntohs(addr.sin_port);
}

bool parsePort(const std::string& text, std::uint16_t& port) {
    unsigned value = 0;
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, value);
    if (ec != std::errc() || ptr != end || value > 65535) return false;
    port = static_cast<std::uint16_t>(value);
    return true;
}

}  // namespace netlab
