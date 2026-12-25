#include "dns_resolver.hpp"
#include "netlab/socket.hpp"

#include <cstdint>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    int argi = 1;
    if (argi < argc && std::string(argv[argi]) == "dns") ++argi;  // support `netlab-dns dns example.com`
    if (argi >= argc) {
        std::cerr << "Usage: " << argv[0] << " <domain> [--type A|AAAA] [--server 8.8.8.8] [--port 53]\n";
        return 1;
    }

    const std::string domain = argv[argi++];
    netlab::dns::RecordType type = netlab::dns::RecordType::A;
    std::string server = "8.8.8.8";
    std::uint16_t port = 53;

    for (; argi < argc; ++argi) {
        const std::string opt = argv[argi];
        if (opt == "--type" && argi + 1 < argc) {
            const std::string t = argv[++argi];
            if (t == "A") type = netlab::dns::RecordType::A;
            else if (t == "AAAA") type = netlab::dns::RecordType::AAAA;
            else {
                std::cerr << "Unsupported record type: " << t << "\n";
                return 1;
            }
        } else if (opt == "--server" && argi + 1 < argc) {
            server = argv[++argi];
        } else if (opt == "--port" && argi + 1 < argc) {
            if (!netlab::parsePort(argv[++argi], port) || port == 0) {
                std::cerr << "Invalid port\n";
                return 1;
            }
        }
    }

    try {
        const auto msg = netlab::dns::resolveDns(domain, type, server, port);
        if (msg.rcode != 0) {
            std::cerr << "DNS error RCODE=" << static_cast<int>(msg.rcode) << "\n";
            return 1;
        }
        for (const auto& ans : msg.answers) {
            const char* tname = (ans.type == 1) ? "A" : (ans.type == 28 ? "AAAA" : "OTHER");
            std::cout << ans.name << " " << ans.ttl << " IN " << tname << " " << ans.value << "\n";
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
