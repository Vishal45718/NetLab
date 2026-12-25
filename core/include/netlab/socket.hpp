#pragma once
#include <netinet/in.h>

#include <cstdint>
#include <string>

namespace netlab {

// Move-only RAII owner of a file descriptor.
class Socket {
public:
    Socket() = default;
    explicit Socket(int fd) : fd_(fd) {}
    ~Socket() { reset(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept : fd_(other.release()) {}
    Socket& operator=(Socket&& other) noexcept;

    int fd() const { return fd_; }
    bool valid() const { return fd_ >= 0; }
    int release();
    void reset();

private:
    int fd_ = -1;
};

// All functions below throw std::runtime_error (or std::system_error) on failure.
void setNonBlocking(int fd);
Socket listenTcp(const std::string& host, std::uint16_t port, int backlog = 128);
Socket connectTcp(const std::string& host, std::uint16_t port);
Socket bindUdp(const std::string& host, std::uint16_t port);
Socket createUdpSocket();
sockaddr_in resolveIpv4(const std::string& host, std::uint16_t port);
std::string formatEndpoint(const sockaddr_in& addr);
std::uint16_t localPort(int fd);

// Strict decimal port parser. Returns false for anything outside 0-65535.
bool parsePort(const std::string& text, std::uint16_t& port);

}  // namespace netlab
