#include "dns_packet.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>

#include <stdexcept>

namespace netlab::dns {
namespace {

std::uint16_t readU16(const std::vector<std::uint8_t>& buf, std::size_t off) {
    if (off + 2 > buf.size()) throw std::runtime_error("DNS packet truncated (u16)");
    return static_cast<std::uint16_t>((buf[off] << 8) | buf[off + 1]);
}

std::uint32_t readU32(const std::vector<std::uint8_t>& buf, std::size_t off) {
    if (off + 4 > buf.size()) throw std::runtime_error("DNS packet truncated (u32)");
    return (static_cast<std::uint32_t>(buf[off]) << 24) |
           (static_cast<std::uint32_t>(buf[off + 1]) << 16) |
           (static_cast<std::uint32_t>(buf[off + 2]) << 8) |
           static_cast<std::uint32_t>(buf[off + 3]);
}

void writeU16(std::vector<std::uint8_t>& buf, std::uint16_t v) {
    buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

}  // namespace

std::vector<std::uint8_t> encodeDomainName(const std::string& domain) {
    if (domain.empty() || domain.size() > 253) {
        throw std::runtime_error("Invalid domain name length");
    }
    std::vector<std::uint8_t> out;
    std::size_t start = 0;
    while (start < domain.size()) {
        const std::size_t dot = domain.find('.', start);
        const std::size_t end = (dot == std::string::npos) ? domain.size() : dot;
        const std::size_t len = end - start;
        if (len == 0 || len > 63) {
            throw std::runtime_error("Invalid DNS label length");
        }
        out.push_back(static_cast<std::uint8_t>(len));
        for (std::size_t i = start; i < end; ++i) {
            out.push_back(static_cast<std::uint8_t>(domain[i]));
        }
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    out.push_back(0);
    return out;
}

std::string decodeDomainName(const std::vector<std::uint8_t>& packet, std::size_t& offset) {
    std::string name;
    std::size_t cur = offset;
    bool jumped = false;
    std::size_t jumps = 0;
    constexpr std::size_t kMaxJumps = 16;

    while (true) {
        if (cur >= packet.size()) throw std::runtime_error("DNS name out of bounds");
        const std::uint8_t len = packet[cur];

        if ((len & 0xC0) == 0xC0) {
            if (cur + 1 >= packet.size()) throw std::runtime_error("DNS compression pointer truncated");
            if (++jumps > kMaxJumps) throw std::runtime_error("DNS compression pointer loop");
            const std::size_t ptr = ((len & 0x3F) << 8) | packet[cur + 1];
            if (ptr >= packet.size()) throw std::runtime_error("DNS compression pointer out of bounds");
            if (!jumped) offset = cur + 2;
            jumped = true;
            cur = ptr;
            continue;
        }
        if ((len & 0xC0) != 0) {
            throw std::runtime_error("Invalid DNS label type");
        }
        ++cur;
        if (len == 0) {
            if (!jumped) offset = cur;
            break;
        }
        if (cur + len > packet.size()) throw std::runtime_error("DNS label truncated");
        if (!name.empty()) name.push_back('.');
        name.append(reinterpret_cast<const char*>(packet.data() + cur), len);
        cur += len;
    }
    return name;
}

std::vector<std::uint8_t> buildDnsQuery(std::uint16_t id, const std::string& domain, RecordType type) {
    std::vector<std::uint8_t> pkt;
    pkt.reserve(64);
    writeU16(pkt, id);
    writeU16(pkt, 0x0100);  // Standard query, Recursion Desired (RD=1)
    writeU16(pkt, 1);       // QDCOUNT = 1
    writeU16(pkt, 0);       // ANCOUNT = 0
    writeU16(pkt, 0);       // NSCOUNT = 0
    writeU16(pkt, 0);       // ARCOUNT = 0

    const auto qname = encodeDomainName(domain);
    pkt.insert(pkt.end(), qname.begin(), qname.end());
    writeU16(pkt, static_cast<std::uint16_t>(type));
    writeU16(pkt, 1);  // QCLASS = IN
    return pkt;
}

DnsMessage parseDnsResponse(const std::vector<std::uint8_t>& packet, std::uint16_t expectedId) {
    if (packet.size() < 12) throw std::runtime_error("DNS packet smaller than 12-byte header");

    DnsMessage msg;
    msg.id = readU16(packet, 0);
    if (msg.id != expectedId) {
        throw std::runtime_error("DNS Transaction ID mismatch");
    }
    msg.flags = readU16(packet, 2);
    if ((msg.flags & 0x8000) == 0) {
        throw std::runtime_error("DNS packet is not a response (QR=0)");
    }
    msg.rcode = static_cast<std::uint8_t>(msg.flags & 0x000F);

    const std::uint16_t qdcount = readU16(packet, 4);
    const std::uint16_t ancount = readU16(packet, 6);

    std::size_t off = 12;
    for (std::uint16_t i = 0; i < qdcount; ++i) {
        (void)decodeDomainName(packet, off);
        off += 4;  // QTYPE + QCLASS
        if (off > packet.size()) throw std::runtime_error("DNS question truncated");
    }

    for (std::uint16_t i = 0; i < ancount; ++i) {
        DnsRecord rec;
        rec.name = decodeDomainName(packet, off);
        rec.type = readU16(packet, off);
        rec.rclass = readU16(packet, off + 2);
        rec.ttl = readU32(packet, off + 4);
        const std::uint16_t rdlength = readU16(packet, off + 8);
        off += 10;
        if (off + rdlength > packet.size()) throw std::runtime_error("DNS RDATA truncated");

        if (rec.type == static_cast<std::uint16_t>(RecordType::A) && rdlength == 4) {
            char ip[INET_ADDRSTRLEN]{};
            if (inet_ntop(AF_INET, packet.data() + off, ip, sizeof(ip))) rec.value = ip;
        } else if (rec.type == static_cast<std::uint16_t>(RecordType::AAAA) && rdlength == 16) {
            char ip[INET6_ADDRSTRLEN]{};
            if (inet_ntop(AF_INET6, packet.data() + off, ip, sizeof(ip))) rec.value = ip;
        }
        off += rdlength;
        msg.answers.push_back(std::move(rec));
    }
    return msg;
}

}  // namespace netlab::dns
