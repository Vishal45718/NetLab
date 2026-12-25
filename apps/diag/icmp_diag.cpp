#include "icmp_diag.hpp"
#include "netlab/socket.hpp"

#include <arpa/inet.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <numeric>

namespace netlab::diag {
namespace {

Socket openRawIcmpSocket() {
    const int fd = ::socket(AF_INET, SOCK_RAW | SOCK_CLOEXEC, IPPROTO_ICMP);
    if (fd < 0) {
        if (errno == EPERM || errno == EACCES) {
            throw PermissionDeniedError(
                "Raw ICMP socket requires root or CAP_NET_RAW. "
                "Run with sudo or: sudo setcap cap_net_raw+ep ./build/netlab");
        }
        throw std::runtime_error(std::string("socket(SOCK_RAW) failed: ") + std::strerror(errno));
    }
    return Socket(fd);
}

std::vector<std::uint8_t> buildEchoRequest(std::uint16_t id, std::uint16_t seq) {
    std::vector<std::uint8_t> pkt(sizeof(icmphdr) + 16, 0);
    auto* hdr = reinterpret_cast<icmphdr*>(pkt.data());
    hdr->type = ICMP_ECHO;
    hdr->code = 0;
    hdr->un.echo.id = htons(id);
    hdr->un.echo.sequence = htons(seq);
    hdr->checksum = 0;
    hdr->checksum = internetChecksum(pkt.data(), pkt.size());
    return pkt;
}

}  // namespace

std::uint16_t internetChecksum(const void* data, std::size_t len) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t sum = 0;
    for (std::size_t i = 0; i + 1 < len; i += 2) {
        sum += static_cast<std::uint16_t>((bytes[i] << 8) | bytes[i + 1]);
    }
    if (len & 1) {
        sum += static_cast<std::uint16_t>(bytes[len - 1] << 8);
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return htons(static_cast<std::uint16_t>(~sum));
}

PingStats runPing(const std::string& host, int count, int timeoutMs) {
    Socket sock = openRawIcmpSocket();
    const sockaddr_in dest = resolveIpv4(host, 0);

    char ipBuf[INET_ADDRSTRLEN]{};
    inet_ntop(AF_INET, &dest.sin_addr, ipBuf, sizeof(ipBuf));

    PingStats stats;
    stats.targetIp = ipBuf;
    const auto pid = static_cast<std::uint16_t>(::getpid() & 0xFFFF);

    std::vector<double> rtts;
    std::array<std::uint8_t, 1500> rxBuf{};

    for (int seq = 1; seq <= count; ++seq) {
        const auto pkt = buildEchoRequest(pid, static_cast<std::uint16_t>(seq));
        const auto t0 = std::chrono::steady_clock::now();
        const ssize_t sent = ::sendto(sock.fd(), pkt.data(), pkt.size(), 0,
                                      reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        if (sent < 0) {
            throw std::runtime_error(std::string("ICMP sendto failed: ") + std::strerror(errno));
        }
        ++stats.transmitted;

        const auto deadline = t0 + std::chrono::milliseconds(timeoutMs);
        bool gotReply = false;
        while (true) {
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
            if (remaining <= 0) break;
            pollfd pfd{sock.fd(), POLLIN, 0};
            const int ready = ::poll(&pfd, 1, static_cast<int>(remaining));
            if (ready <= 0) break;
            sockaddr_in from{};
            socklen_t fromLen = sizeof(from);
            const ssize_t n = ::recvfrom(sock.fd(), rxBuf.data(), rxBuf.size(), 0,
                                         reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n >= static_cast<ssize_t>(sizeof(iphdr) + sizeof(icmphdr))) {
                const auto* ip = reinterpret_cast<const iphdr*>(rxBuf.data());
                if (ip->ihl < 5) continue;
                const std::size_t ipLen = static_cast<std::size_t>(ip->ihl) * 4;
                if (n >= static_cast<ssize_t>(ipLen + sizeof(icmphdr))) {
                    const auto* icmp = reinterpret_cast<const icmphdr*>(rxBuf.data() + ipLen);
                    if (icmp->type == ICMP_ECHOREPLY && ntohs(icmp->un.echo.id) == pid &&
                        ntohs(icmp->un.echo.sequence) == static_cast<std::uint16_t>(seq)) {
                        const double rtt =
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        rtts.push_back(rtt);
                        ++stats.received;
                        gotReply = true;
                        std::cout << n - static_cast<ssize_t>(ipLen) << " bytes from " << stats.targetIp
                                  << ": icmp_seq=" << ntohs(icmp->un.echo.sequence)
                                  << " ttl=" << static_cast<int>(ip->ttl)
                                  << " time=" << rtt << " ms\n";
                        break;
                    }
                }
            }
        }
        if (!gotReply) {
            std::cout << "Request timeout for icmp_seq " << seq << "\n";
        }
    }

    if (stats.transmitted > 0) {
        stats.lossPercent = (static_cast<double>(stats.transmitted - stats.received) / stats.transmitted) * 100.0;
    }
    if (!rtts.empty()) {
        stats.minMs = *std::min_element(rtts.begin(), rtts.end());
        stats.maxMs = *std::max_element(rtts.begin(), rtts.end());
        stats.avgMs = std::accumulate(rtts.begin(), rtts.end(), 0.0) / static_cast<double>(rtts.size());
    }
    return stats;
}

std::vector<TraceHop> runTrace(const std::string& host, int maxHops, int timeoutMs) {
    Socket sock = openRawIcmpSocket();
    const sockaddr_in dest = resolveIpv4(host, 0);
    const auto pid = static_cast<std::uint16_t>(::getpid() & 0xFFFF);

    std::vector<TraceHop> hops;
    std::array<std::uint8_t, 1500> rxBuf{};

    for (int ttl = 1; ttl <= maxHops; ++ttl) {
        if (::setsockopt(sock.fd(), IPPROTO_IP, IP_TTL, &ttl, sizeof(ttl)) < 0) {
            throw std::runtime_error(std::string("setsockopt(IP_TTL) failed: ") + std::strerror(errno));
        }

        const auto pkt = buildEchoRequest(pid, static_cast<std::uint16_t>(ttl));
        const auto t0 = std::chrono::steady_clock::now();
        const ssize_t sent = ::sendto(sock.fd(), pkt.data(), pkt.size(), 0,
                                      reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        if (sent < 0) {
            throw std::runtime_error(std::string("ICMP sendto failed: ") + std::strerror(errno));
        }

        TraceHop hop;
        hop.ttl = ttl;

        pollfd pfd{sock.fd(), POLLIN, 0};
        const int ready = ::poll(&pfd, 1, timeoutMs);
        if (ready > 0) {
            sockaddr_in from{};
            socklen_t fromLen = sizeof(from);
            const ssize_t n = ::recvfrom(sock.fd(), rxBuf.data(), rxBuf.size(), 0,
                                         reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n >= static_cast<ssize_t>(sizeof(iphdr) + sizeof(icmphdr))) {
                const auto* ip = reinterpret_cast<const iphdr*>(rxBuf.data());
                if (ip->ihl >= 5) {
                    const std::size_t ipLen = static_cast<std::size_t>(ip->ihl) * 4;
                    if (n >= static_cast<ssize_t>(ipLen + sizeof(icmphdr))) {
                        const auto* icmp = reinterpret_cast<const icmphdr*>(rxBuf.data() + ipLen);
                        if (icmp->type == ICMP_ECHOREPLY && ntohs(icmp->un.echo.id) != pid) {
                            hops.push_back(hop);
                            continue;
                        }
                        char routerBuf[INET_ADDRSTRLEN]{};
                        inet_ntop(AF_INET, &from.sin_addr, routerBuf, sizeof(routerBuf));
                        hop.responded = true;
                        hop.routerIp = routerBuf;
                        hop.rttMs =
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        if (icmp->type == ICMP_ECHOREPLY) hop.reachedDestination = true;
                        else if (icmp->type == ICMP_DEST_UNREACH) hop.unreachable = true;
                    }
                }
            }
        }

        hops.push_back(hop);
        if (hop.reachedDestination || hop.unreachable) break;
    }
    return hops;
}

}  // namespace netlab::diag
