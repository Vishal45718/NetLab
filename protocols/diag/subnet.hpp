#pragma once

#include <cstdint>
#include <string>

namespace netlab::diag {

struct SubnetInfo {
    std::string input;
    std::uint32_t ip = 0;
    std::uint8_t prefix = 0;
    std::uint32_t mask = 0;
    std::uint32_t network = 0;
    std::uint32_t broadcast = 0;
    std::uint32_t firstHost = 0;
    std::uint32_t lastHost = 0;
    std::uint64_t totalAddresses = 0;
    std::uint64_t usableHosts = 0;

    std::string ipStr() const;
    std::string maskStr() const;
    std::string networkStr() const;
    std::string broadcastStr() const;
    std::string firstHostStr() const;
    std::string lastHostStr() const;
};

SubnetInfo calculateSubnet(const std::string& cidr);
std::string formatIpv4HostOrder(std::uint32_t addr);

}  // namespace netlab::diag
