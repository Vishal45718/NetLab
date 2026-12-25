#include "rftp_packet.hpp"

#include <stdexcept>

namespace netlab::rftp {
namespace {

constexpr std::size_t kHeaderSize = 11;  // type(1) + seq(4) + len(2) + checksum(4)

void writeU16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

void writeU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

std::uint16_t readU16(const std::vector<std::uint8_t>& in, std::size_t off) {
    return static_cast<std::uint16_t>((in[off] << 8) | in[off + 1]);
}

std::uint32_t readU32(const std::vector<std::uint8_t>& in, std::size_t off) {
    return (static_cast<std::uint32_t>(in[off]) << 24) |
           (static_cast<std::uint32_t>(in[off + 1]) << 16) |
           (static_cast<std::uint32_t>(in[off + 2]) << 8) |
           static_cast<std::uint32_t>(in[off + 3]);
}

std::uint32_t computePacketChecksum(const std::vector<std::uint8_t>& wire) {
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < wire.size(); ++i) {
        if (i >= 7 && i < 11) continue;  // skip checksum field itself
        hash ^= wire[i];
        hash *= 16777619u;
    }
    return hash;
}

}  // namespace

std::uint32_t fnv1a32(const std::vector<std::uint8_t>& data) {
    std::uint32_t hash = 2166136261u;
    for (std::uint8_t b : data) {
        hash ^= b;
        hash *= 16777619u;
    }
    return hash;
}

std::vector<std::uint8_t> serializePacket(const RftpPacket& pkt) {
    if (pkt.payload.size() > 1400) {
        throw std::runtime_error("RFTP payload exceeds 1400 bytes");
    }
    std::vector<std::uint8_t> wire;
    wire.reserve(kHeaderSize + pkt.payload.size());
    wire.push_back(static_cast<std::uint8_t>(pkt.type));
    writeU32(wire, pkt.seq);
    writeU16(wire, static_cast<std::uint16_t>(pkt.payload.size()));
    writeU32(wire, 0);  // placeholder for checksum
    wire.insert(wire.end(), pkt.payload.begin(), pkt.payload.end());

    const std::uint32_t csum = computePacketChecksum(wire);
    wire[7] = static_cast<std::uint8_t>((csum >> 24) & 0xFF);
    wire[8] = static_cast<std::uint8_t>((csum >> 16) & 0xFF);
    wire[9] = static_cast<std::uint8_t>((csum >> 8) & 0xFF);
    wire[10] = static_cast<std::uint8_t>(csum & 0xFF);
    return wire;
}

RftpPacket deserializePacket(const std::vector<std::uint8_t>& wire) {
    if (wire.size() < kHeaderSize) {
        throw std::runtime_error("RFTP packet smaller than 11-byte header");
    }
    RftpPacket pkt;
    const std::uint8_t rawType = wire[0];
    if (rawType < static_cast<std::uint8_t>(PacketType::Data) ||
        rawType > static_cast<std::uint8_t>(PacketType::FinAck)) {
        throw std::runtime_error("RFTP invalid packet type");
    }
    pkt.type = static_cast<PacketType>(rawType);
    pkt.seq = readU32(wire, 1);
    pkt.length = readU16(wire, 5);
    pkt.checksum = readU32(wire, 7);

    if (wire.size() != kHeaderSize + pkt.length) {
        throw std::runtime_error("RFTP packet length mismatch");
    }
    if (pkt.checksum != computePacketChecksum(wire)) {
        throw std::runtime_error("RFTP checksum mismatch");
    }
    pkt.payload.assign(wire.begin() + kHeaderSize, wire.end());
    return pkt;
}

}  // namespace netlab::rftp
