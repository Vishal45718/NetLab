#include "http_server.hpp"
#include "netlab/logger.hpp"
#include "netlab/socket.hpp"

#include <csignal>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

namespace {
volatile bool g_stop = false;
void onSignal(int) { g_stop = true; }
}  // namespace

int main(int argc, char* argv[]) {
    std::uint16_t port = 8080;
    std::filesystem::path docRoot = "apps/http/www";
    std::string host = "0.0.0.0";

    if (argc >= 2 && !netlab::parsePort(argv[1], port)) {
        std::cerr << "Usage: " << argv[0] << " [port] [doc_root] [host]\n";
        return 1;
    }
    if (argc >= 3) docRoot = argv[2];
    if (argc >= 4) host = argv[3];

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    try {
        netlab::http::HttpServer server(port, docRoot, host);
        netlab::log(netlab::LogLevel::Info,
                    "HTTP/1.1 server listening on " + host + ":" + std::to_string(server.port()) +
                        " serving " + docRoot.string());
        server.run(g_stop);
    } catch (const std::exception& ex) {
        netlab::log(netlab::LogLevel::Error, ex.what());
        return 1;
    }
    return 0;
}
