#pragma once

#include "http_parser.hpp"
#include "http_types.hpp"
#include "netlab/socket.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace netlab::proxy {

struct BackendEndpoint {
    std::string host;
    std::uint16_t port = 0;
    bool healthy = true;
    std::uint64_t requestsServed = 0;
    std::uint64_t failures = 0;
};

class ReverseProxy {
public:
    ReverseProxy(std::uint16_t listenPort, std::vector<BackendEndpoint> backends,
                 int backendTimeoutMs = 1500, const std::string& host = "0.0.0.0");

    std::uint16_t port() const { return localPort(listenSock_.fd()); }
    void run(const volatile bool& stopFlag);

    // Exposed for unit/integration testing
    int selectNextHealthyBackend();
    void checkBackendsHealth();
    std::string metricsJson() const;

private:
    Socket listenSock_;
    std::vector<BackendEndpoint> backends_;
    int backendTimeoutMs_;
    std::size_t rrCursor_ = 0;
    mutable std::mutex mu_;
    std::atomic<std::uint64_t> totalRequests_{0};
    std::atomic<std::uint64_t> totalErrors_{0};

    void handleClient(Socket clientSock, const std::string& clientIp);
    bool forwardToBackend(BackendEndpoint& backend, const std::string& rawRequest,
                          std::string& rawResponse);
};

}  // namespace netlab::proxy
