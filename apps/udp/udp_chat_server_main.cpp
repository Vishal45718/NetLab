#include "udp_chat_server.hpp"
#include "netlab/logger.hpp"
#include "netlab/socket.hpp"

#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>

namespace {
volatile bool g_stop = false;
void onSignal(int) { g_stop = true; }
}  // namespace

int main(int argc, char* argv[]) {
    std::string host = "0.0.0.0";
    std::uint16_t port = 9002;
    if (argc >= 2 && !netlab::parsePort(argv[1], port)) {
        std::cerr << "Usage: " << argv[0] << " [port] [host]\n";
        return 1;
    }
    if (argc >= 3) host = argv[2];

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    try {
        netlab::UdpChatServer server(port, std::chrono::seconds(30), host);
        netlab::log(netlab::LogLevel::Info,
                    "UDP chat server listening on " + host + ":" + std::to_string(server.port()));
        server.run(g_stop);
    } catch (const std::exception& ex) {
        netlab::log(netlab::LogLevel::Error, ex.what());
        return 1;
    }
    return 0;
}
