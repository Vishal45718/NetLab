#include "reverse_proxy.hpp"
#include "netlab/logger.hpp"
#include "netlab/socket.hpp"

#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {
volatile bool g_stop = false;
void onSignal(int) { g_stop = true; }
}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <listen_port> <host:port> [host:port ...]\n";
        return 1;
    }

    std::uint16_t listenPort = 0;
    if (!netlab::parsePort(argv[1], listenPort)) {
        std::cerr << "Invalid listen port: " << argv[1] << "\n";
        return 1;
    }

    std::vector<netlab::proxy::BackendEndpoint> backends;
    for (int i = 2; i < argc; ++i) {
        const std::string spec = argv[i];
        const auto colon = spec.rfind(':');
        if (colon == std::string::npos) {
            std::cerr << "Invalid backend (expected host:port): " << spec << "\n";
            return 1;
        }
        std::uint16_t bport = 0;
        if (!netlab::parsePort(spec.substr(colon + 1), bport) || bport == 0) {
            std::cerr << "Invalid backend port: " << spec << "\n";
            return 1;
        }
        backends.push_back({spec.substr(0, colon), bport, true, 0, 0});
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    try {
        netlab::proxy::ReverseProxy proxy(listenPort, std::move(backends));
        netlab::log(netlab::LogLevel::Info,
                    "Reverse proxy listening on 0.0.0.0:" + std::to_string(proxy.port()));
        proxy.run(g_stop);
    } catch (const std::exception& ex) {
        netlab::log(netlab::LogLevel::Error, ex.what());
        return 1;
    }
    return 0;
}
