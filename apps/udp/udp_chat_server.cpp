#include "udp_chat_server.hpp"

#include "netlab/logger.hpp"

#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace netlab {
namespace {

constexpr std::size_t kMaxUdpClients = 256;
constexpr std::size_t kMaxUdpNameLen = 32;

std::string sanitizeName(const std::string& raw) {
    std::string out;
    out.reserve(std::min(raw.size(), kMaxUdpNameLen));
    for (unsigned char c : raw) {
        if (out.size() >= kMaxUdpNameLen) break;
        if (c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
    }
    return out;
}

}  // namespace

UdpChatServer::UdpChatServer(std::uint16_t port, std::chrono::milliseconds clientTimeout, const std::string& host)
    : sock_(bindUdp(host, port)), clientTimeout_(clientTimeout) {}

void UdpChatServer::sendTo(const sockaddr_in& peer, const std::string& message) {
    const ssize_t sent = ::sendto(sock_.fd(), message.data(), message.size(), 0,
                                  reinterpret_cast<const sockaddr*>(&peer), sizeof(peer));
    if (sent < 0) {
        log(LogLevel::Warn, std::string("UDP sendto failed: ") + std::strerror(errno));
    }
}

void UdpChatServer::broadcast(const std::string& message, const std::string& excludeKey) {
    for (const auto& [key, client] : clients_) {
        if (key == excludeKey) continue;
        sendTo(client.addr, message);
    }
}

void UdpChatServer::handleDatagram(const std::string& payload, const sockaddr_in& peer,
                                   std::chrono::steady_clock::time_point now) {
    const std::string key = formatEndpoint(peer);
    auto it = clients_.find(key);
    const bool isNew = (it == clients_.end());
    if (isNew) {
        if (clients_.size() >= kMaxUdpClients) {
            sendTo(peer, "ERR server full");
            return;
        }
        it = clients_.emplace(key, UdpClientInfo{peer, key, now}).first;
    } else {
        it->second.lastSeen = now;
    }

    if (payload == "PING") {
        sendTo(peer, "PONG");
        return;
    }

    if (payload == "LEAVE") {
        const std::string name = it->second.name;
        clients_.erase(it);
        broadcast("* " + name + " left");
        return;
    }

    if (payload.rfind("JOIN ", 0) == 0 && payload.size() > 5) {
        const std::string clean = sanitizeName(payload.substr(5));
        if (!clean.empty()) it->second.name = clean;
        if (isNew) {
            broadcast("* " + it->second.name + " joined", key);
        }
        sendTo(peer, "OK " + it->second.name);
        return;
    }

    if (isNew) {
        broadcast("* " + it->second.name + " joined", key);
    }
    broadcast("[" + it->second.name + "] " + payload, key);
}

std::size_t UdpChatServer::pruneExpired(std::chrono::steady_clock::time_point now) {
    std::vector<std::string> expiredNames;
    for (auto it = clients_.begin(); it != clients_.end();) {
        if (now - it->second.lastSeen > clientTimeout_) {
            expiredNames.push_back(it->second.name);
            it = clients_.erase(it);
        } else {
            ++it;
        }
    }
    for (const auto& name : expiredNames) {
        broadcast("* " + name + " timed out");
    }
    return expiredNames.size();
}

void UdpChatServer::run(const volatile bool& stopFlag) {
    std::array<char, 2048> buf{};
    pollfd pfd{sock_.fd(), POLLIN, 0};

    while (!stopFlag) {
        const int ready = ::poll(&pfd, 1, 200);
        if (ready < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error("poll failed: " + std::string(std::strerror(errno)));
        }
        const auto now = std::chrono::steady_clock::now();
        if (ready > 0 && (pfd.revents & POLLIN)) {
            sockaddr_in peer{};
            socklen_t peerLen = sizeof(peer);
            const ssize_t n = ::recvfrom(sock_.fd(), buf.data(), buf.size(), 0,
                                         reinterpret_cast<sockaddr*>(&peer), &peerLen);
            if (n >= 0) {
                handleDatagram(std::string(buf.data(), static_cast<std::size_t>(n)), peer, now);
            }
        }
        pruneExpired(now);
    }
}

}  // namespace netlab
