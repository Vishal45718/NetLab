#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace netlab::dns {

enum class RecordType : std::uint16_t {
    A = 1,
    AAAA = 28,
};

struct DnsRecord {
    std::string name;
    std::uint16_t type = 0;
    std::uint16_t rclass = 0;
    std::uint32_t ttl = 0;
    std::string value;  // IPv4/IPv6 string for A/AAAA, or raw hex/summary
};

struct DnsMessage {
    std::uint16_t id = 0;
    std::uint16_t flags = 0;
    std::uint8_t rcode = 0;
    std::vector<DnsRecord> answers;
};

// Encodes a domain name like "example.com" into DNS wire labels.
std::vector<std::uint8_t> encodeDomainName(const std::string& domain);

// Decodes a DNS name at `offset` (supporting 0xC0 compression pointers).
// Advances `offset` past the name in the wire buffer. Throws on malformed/looping packets.
std::string decodeDomainName(const std::vector<std::uint8_t>& packet, std::size_t& offset);

// Builds a standard recursive DNS query packet (RD=1, QCLASS=IN).
std::vector<std::uint8_t> buildDnsQuery(std::uint16_t id, const std::string& domain, RecordType type);

// Parses a DNS response packet and validates its Transaction ID.
DnsMessage parseDnsResponse(const std::vector<std::uint8_t>& packet, std::uint16_t expectedId);

}  // namespace netlab::dns
