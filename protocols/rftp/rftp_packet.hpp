#pragma once

#include <cstdint>
#include <vector>

namespace netlab::rftp {

enum class PacketType : std::uint8_t {
    Data = 1,
    Ack = 2,
    Fin = 3,
    FinAck = 4,
};

struct RftpPacket {
    PacketType type = PacketType::Data;
    std::uint32_t seq = 0;
    std::uint16_t length = 0;
    std::uint32_t checksum = 0;  // FNV-1a 32-bit over header+payload
    std::vector<std::uint8_t> payload;
};

std::uint32_t fnv1a32(const std::vector<std::uint8_t>& data);
std::vector<std::uint8_t> serializePacket(const RftpPacket& pkt);
RftpPacket deserializePacket(const std::vector<std::uint8_t>& wire);

}  // namespace netlab::rftp
