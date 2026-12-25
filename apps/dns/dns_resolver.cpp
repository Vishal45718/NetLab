#include "dns_resolver.hpp"
#include "netlab/socket.hpp"

#include <poll.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <random>
#include <stdexcept>

namespace netlab::dns {

DnsMessage resolveDns(const std::string& domain, RecordType type,
                      const std::string& dnsServer, std::uint16_t port, int timeoutMs) {
    std::random_device rd;
    const auto txId = static_cast<std::uint16_t>(rd() & 0xFFFF);
    const std::vector<std::uint8_t> query = buildDnsQuery(txId, domain, type);

    Socket sock = createUdpSocket();
    const sockaddr_in serverAddr = resolveIpv4(dnsServer, port);
    const ssize_t sent = ::sendto(sock.fd(), query.data(), query.size(), 0,
                                  reinterpret_cast<const sockaddr*>(&serverAddr), sizeof(serverAddr));
    if (sent < 0) {
        throw std::runtime_error(std::string("DNS sendto failed: ") + std::strerror(errno));
    }

    pollfd pfd{sock.fd(), POLLIN, 0};
    const int ready = ::poll(&pfd, 1, timeoutMs);
    if (ready < 0) {
        throw std::runtime_error(std::string("DNS poll failed: ") + std::strerror(errno));
    }
    if (ready == 0) {
        throw std::runtime_error("DNS query timed out");
    }

    std::array<std::uint8_t, 4096> buf{};
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    const ssize_t n = ::recvfrom(sock.fd(), buf.data(), buf.size(), 0,
                                 reinterpret_cast<sockaddr*>(&from), &fromLen);
    if (n < 0) {
        throw std::runtime_error(std::string("DNS recvfrom failed: ") + std::strerror(errno));
    }

    std::vector<std::uint8_t> resp(buf.begin(), buf.begin() + n);
    return parseDnsResponse(resp, txId);
}

}  // namespace netlab::dns
