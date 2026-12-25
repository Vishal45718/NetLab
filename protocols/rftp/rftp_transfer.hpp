#pragma once

#include "rftp_packet.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace netlab::rftp {

struct FaultProfile {
    std::size_t dropEveryN = 0;       // 0 = disabled
    std::size_t duplicateEveryN = 0;  // 0 = disabled
    std::size_t reorderEveryN = 0;    // 0 = disabled
};

struct TransferStats {
    std::size_t bytesTransferred = 0;
    std::size_t packetsSent = 0;
    std::size_t retransmissions = 0;
    std::size_t finalCwnd = 1;
    bool integrityOk = false;
};

TransferStats transferStopAndWait(const std::vector<std::uint8_t>& data,
                                  std::size_t chunkSize,
                                  const FaultProfile& faults = {});

TransferStats transferGoBackN(const std::vector<std::uint8_t>& data,
                              std::size_t chunkSize,
                              std::size_t initialWindow = 4,
                              bool enableAimd = true,
                              const FaultProfile& faults = {});

}  // namespace netlab::rftp
