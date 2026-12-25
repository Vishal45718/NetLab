#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace netlab::diag {

class PermissionDeniedError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct PingStats {
    std::string targetIp;
    int transmitted = 0;
    int received = 0;
    double lossPercent = 0.0;
    double minMs = 0.0;
    double avgMs = 0.0;
    double maxMs = 0.0;
};

struct TraceHop {
    int ttl = 0;
    bool responded = false;
    bool reachedDestination = false;
    bool unreachable = false;
    std::string routerIp;
    double rttMs = 0.0;
};

std::uint16_t internetChecksum(const void* data, std::size_t len);
PingStats runPing(const std::string& host, int count = 4, int timeoutMs = 1000);
std::vector<TraceHop> runTrace(const std::string& host, int maxHops = 30, int timeoutMs = 1000);

}  // namespace netlab::diag
