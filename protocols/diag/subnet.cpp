#include "subnet.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>

#include <charconv>
#include <stdexcept>

namespace netlab::diag {

std::string formatIpv4HostOrder(std::uint32_t addr) {
    in_addr in{};
    in.s_addr = htonl(addr);
    char buf[INET_ADDRSTRLEN]{};
    if (!inet_ntop(AF_INET, &in, buf, sizeof(buf))) {
        throw std::runtime_error("inet_ntop failed");
    }
    return std::string(buf);
}

std::string SubnetInfo::ipStr() const { return formatIpv4HostOrder(ip); }
std::string SubnetInfo::maskStr() const { return formatIpv4HostOrder(mask); }
std::string SubnetInfo::networkStr() const { return formatIpv4HostOrder(network); }
std::string SubnetInfo::broadcastStr() const { return formatIpv4HostOrder(broadcast); }
std::string SubnetInfo::firstHostStr() const { return formatIpv4HostOrder(firstHost); }
std::string SubnetInfo::lastHostStr() const { return formatIpv4HostOrder(lastHost); }

SubnetInfo calculateSubnet(const std::string& cidr) {
    const auto slash = cidr.find('/');
    if (slash == std::string::npos) {
        throw std::runtime_error("Invalid CIDR (expected a.b.c.d/prefix): " + cidr);
    }

    const std::string ipPart = cidr.substr(0, slash);
    const std::string prefixPart = cidr.substr(slash + 1);

    in_addr in{};
    if (inet_pton(AF_INET, ipPart.c_str(), &in) != 1) {
        throw std::runtime_error("Invalid IPv4 address: " + ipPart);
    }

    unsigned prefixVal = 0;
    const char* end = prefixPart.data() + prefixPart.size();
    const auto [ptr, ec] = std::from_chars(prefixPart.data(), end, prefixVal);
    if (ec != std::errc() || ptr != end || prefixVal > 32) {
        throw std::runtime_error("Invalid CIDR prefix (0-32): " + prefixPart);
    }

    SubnetInfo info;
    info.input = cidr;
    info.ip = ntohl(in.s_addr);
    info.prefix = static_cast<std::uint8_t>(prefixVal);
    info.mask = (prefixVal == 0) ? 0u : (~0u << (32 - prefixVal));
    info.network = info.ip & info.mask;
    info.broadcast = info.network | (~info.mask);
    info.totalAddresses = 1ULL << (32 - prefixVal);

    if (prefixVal == 32) {
        info.usableHosts = 1;
        info.firstHost = info.network;
        info.lastHost = info.network;
    } else if (prefixVal == 31) {
        info.usableHosts = 2;
        info.firstHost = info.network;
        info.lastHost = info.broadcast;
    } else {
        info.usableHosts = info.totalAddresses - 2;
        info.firstHost = info.network + 1;
        info.lastHost = info.broadcast - 1;
    }
    return info;
}

}  // namespace netlab::diag
