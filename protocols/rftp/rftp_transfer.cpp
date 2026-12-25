#include "rftp_transfer.hpp"

#include <algorithm>
#include <deque>
#include <stdexcept>

namespace netlab::rftp {
namespace {

std::vector<std::vector<std::uint8_t>> chunkData(const std::vector<std::uint8_t>& data,
                                                 std::size_t chunkSize) {
    if (chunkSize == 0) {
        throw std::invalid_argument("RFTP chunkSize must be greater than 0");
    }
    if (chunkSize > 1400) {
        throw std::invalid_argument("RFTP chunkSize exceeds 1400 bytes");
    }
    std::vector<std::vector<std::uint8_t>> chunks;
    if (data.empty()) {
        chunks.emplace_back();
        return chunks;
    }
    for (std::size_t off = 0; off < data.size(); off += chunkSize) {
        const std::size_t len = std::min(chunkSize, data.size() - off);
        chunks.emplace_back(data.begin() + static_cast<std::ptrdiff_t>(off),
                            data.begin() + static_cast<std::ptrdiff_t>(off + len));
    }
    return chunks;
}

class DeterministicChannel {
public:
    explicit DeterministicChannel(FaultProfile faults) : faults_(faults) {}

    void send(const std::vector<std::uint8_t>& wire) {
        ++txCount_;
        if (faults_.dropEveryN > 0 && (txCount_ % faults_.dropEveryN) == 0) {
            return;  // simulated packet loss
        }
        if (faults_.reorderEveryN > 0 && (txCount_ % faults_.reorderEveryN) == 0 && !queue_.empty()) {
            auto front = std::move(queue_.front());
            queue_.pop_front();
            queue_.push_back(wire);
            queue_.push_back(std::move(front));
        } else {
            queue_.push_back(wire);
        }
        if (faults_.duplicateEveryN > 0 && (txCount_ % faults_.duplicateEveryN) == 0) {
            queue_.push_back(wire);  // simulated duplicate
        }
    }

    bool empty() const { return queue_.empty(); }

    std::vector<std::uint8_t> pop() {
        auto w = std::move(queue_.front());
        queue_.pop_front();
        return w;
    }

private:
    FaultProfile faults_;
    std::size_t txCount_ = 0;
    std::deque<std::vector<std::uint8_t>> queue_;
};

}  // namespace

TransferStats transferStopAndWait(const std::vector<std::uint8_t>& data,
                                  std::size_t chunkSize,
                                  const FaultProfile& faults) {
    const auto chunks = chunkData(data, chunkSize);
    DeterministicChannel channel(faults);

    std::vector<std::uint8_t> received;
    received.reserve(data.size());
    std::uint32_t expectedSeq = 0;

    TransferStats stats;
    constexpr std::size_t kMaxRetriesPerPacket = 1000;
    for (std::uint32_t seq = 0; seq < chunks.size(); ++seq) {
        std::size_t attempts = 0;
        while (true) {
            if (++attempts > kMaxRetriesPerPacket) {
                throw std::runtime_error("RFTP Stop-and-Wait exceeded max retransmissions");
            }
            RftpPacket pkt{PacketType::Data, seq, static_cast<std::uint16_t>(chunks[seq].size()), 0, chunks[seq]};
            channel.send(serializePacket(pkt));
            ++stats.packetsSent;

            bool acked = false;
            while (!channel.empty()) {
                const RftpPacket rx = deserializePacket(channel.pop());
                if (rx.type == PacketType::Data && rx.seq == expectedSeq) {
                    received.insert(received.end(), rx.payload.begin(), rx.payload.end());
                    ++expectedSeq;
                    acked = true;
                }
            }
            if (acked) break;
            ++stats.retransmissions;
        }
    }

    stats.bytesTransferred = received.size();
    stats.finalCwnd = 1;
    stats.integrityOk = (fnv1a32(data) == fnv1a32(received));
    return stats;
}

TransferStats transferGoBackN(const std::vector<std::uint8_t>& data,
                              std::size_t chunkSize,
                              std::size_t initialWindow,
                              bool enableAimd,
                              const FaultProfile& faults) {
    const auto chunks = chunkData(data, chunkSize);
    DeterministicChannel channel(faults);

    std::vector<std::uint8_t> received;
    received.reserve(data.size());

    std::uint32_t base = 0;
    std::uint32_t expectedSeq = 0;
    std::size_t cwnd = std::max<std::size_t>(1, initialWindow);
    constexpr std::size_t kMaxWindow = 16;

    TransferStats stats;
    constexpr std::size_t kMaxStalledRounds = 1000;
    std::size_t stalledRounds = 0;
    while (base < chunks.size()) {
        const std::uint32_t windowEnd =
            static_cast<std::uint32_t>(std::min<std::size_t>(chunks.size(), base + cwnd));

        for (std::uint32_t seq = base; seq < windowEnd; ++seq) {
            RftpPacket pkt{PacketType::Data, seq, static_cast<std::uint16_t>(chunks[seq].size()), 0, chunks[seq]};
            channel.send(serializePacket(pkt));
            ++stats.packetsSent;
        }

        std::uint32_t prevBase = base;
        while (!channel.empty()) {
            const RftpPacket rx = deserializePacket(channel.pop());
            if (rx.type == PacketType::Data && rx.seq == expectedSeq) {
                received.insert(received.end(), rx.payload.begin(), rx.payload.end());
                ++expectedSeq;
            }
        }
        base = expectedSeq;

        if (base < windowEnd) {
            // Loss or reordering occurred -> Go-Back-N retransmission from `base`
            ++stats.retransmissions;
            if (base == prevBase && ++stalledRounds > kMaxStalledRounds) {
                throw std::runtime_error("RFTP Go-Back-N exceeded max stalled rounds");
            }
            if (enableAimd) {
                cwnd = std::max<std::size_t>(1, cwnd / 2);  // Multiplicative Decrease
            }
        } else if (base > prevBase && enableAimd) {
            stalledRounds = 0;
            cwnd = std::min(kMaxWindow, cwnd + 1);  // Additive Increase
        } else if (base > prevBase) {
            stalledRounds = 0;
        }
    }

    stats.bytesTransferred = received.size();
    stats.finalCwnd = cwnd;
    stats.integrityOk = (fnv1a32(data) == fnv1a32(received));
    return stats;
}

}  // namespace netlab::rftp
