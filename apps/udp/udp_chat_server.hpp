#pragma once

#include "netlab/socket.hpp"

#include <netinet/in.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace netlab {

struct UdpClientInfo {
    sockaddr_in addr{};
    std::string name;
    std::chrono::steady_clock::time_point lastSeen{};
};

class UdpChatServer {
public:
    explicit UdpChatServer(std::uint16_t port,
                           std::chrono::milliseconds clientTimeout = std::chrono::seconds(30),
                           const std::string& host = "0.0.0.0");

    std::uint16_t port() const { return localPort(sock_.fd()); }
    int fd() const { return sock_.fd(); }
    std::size_t clientCount() const { return clients_.size(); }

    // Processes one incoming datagram if available (non-blocking or after poll).
    void handleDatagram(const std::string& payload, const sockaddr_in& peer,
                        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    // Removes clients that have not sent any datagram within clientTimeout_.
    std::size_t pruneExpired(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    // Runs the poll() event loop until stopFlag becomes true.
    void run(const volatile bool& stopFlag);

private:
    void broadcast(const std::string& message, const std::string& excludeKey = "");
    void sendTo(const sockaddr_in& peer, const std::string& message);

    Socket sock_;
    std::chrono::milliseconds clientTimeout_;
    std::unordered_map<std::string, UdpClientInfo> clients_;
};

}  // namespace netlab
