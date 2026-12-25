#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <csignal>
#include <exception>
#include <iostream>
#include <string>

#include "chat_server.hpp"
#include "netlab/logger.hpp"

namespace {
volatile std::sig_atomic_t stopDescriptor = -1;

void onSignal(int) {
    const int saved = errno;
    const char byte = 1;
    (void)!write(stopDescriptor, &byte, 1);
    errno = saved;
}

const char* const usage =
    "usage: netlab-chat-server [--host ADDR] [--port N] [--max-clients N] [--debug]\n";
}  // namespace

int main(int argc, char** argv) {
    netlab::chat::ServerConfig config;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help") {
            std::cout << usage;
            return 0;
        }
        if (arg == "--debug") {
            netlab::setLogLevel(netlab::LogLevel::Debug);
            continue;
        }
        bool ok = false;
        if (i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--host") {
                config.host = value;
                ok = !value.empty();
            } else if (arg == "--port") {
                ok = netlab::parsePort(value, config.port);
            } else if (arg == "--max-clients") {
                const char* end = value.data() + value.size();
                const auto [ptr, ec] = std::from_chars(value.data(), end, config.maxClients);
                ok = ec == std::errc() && ptr == end && config.maxClients > 0;
            }
        }
        if (!ok) {
            std::cerr << usage;
            return 2;
        }
    }
    try {
        netlab::chat::ChatServer server(config);
        stopDescriptor = server.stopFd();
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        std::signal(SIGPIPE, SIG_IGN);  // a closed log pipe must not kill the server
        server.run();
    } catch (const std::exception& error) {
        netlab::log(netlab::LogLevel::Error, error.what());
        return 1;
    }
    return 0;
}
