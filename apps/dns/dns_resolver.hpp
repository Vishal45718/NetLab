#pragma once

#include "dns_packet.hpp"

#include <cstdint>
#include <string>

namespace netlab::dns {

DnsMessage resolveDns(const std::string& domain, RecordType type = RecordType::A,
                      const std::string& dnsServer = "8.8.8.8", std::uint16_t port = 53,
                      int timeoutMs = 2000);

}  // namespace netlab::dns
