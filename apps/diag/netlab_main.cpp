#include "icmp_diag.hpp"
#include "subnet.hpp"

#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage:\n"
                  << "  " << argv[0] << " subnet <cidr>\n"
                  << "  " << argv[0] << " ping <host> [count]\n"
                  << "  " << argv[0] << " trace <host> [max_hops]\n";
        return 1;
    }

    const std::string cmd = argv[1];
    const std::string target = argv[2];

    try {
        if (cmd == "subnet") {
            const auto info = netlab::diag::calculateSubnet(target);
            std::cout << "Input:      " << info.input << "\n"
                      << "IP:         " << info.ipStr() << "\n"
                      << "Netmask:    " << info.maskStr() << " (/" << static_cast<int>(info.prefix) << ")\n"
                      << "Network:    " << info.networkStr() << "\n"
                      << "Broadcast:  " << info.broadcastStr() << "\n"
                      << "First Host: " << info.firstHostStr() << "\n"
                      << "Last Host:  " << info.lastHostStr() << "\n"
                      << "Total IPs:  " << info.totalAddresses << "\n"
                      << "Usable:     " << info.usableHosts << "\n";
            return 0;
        }
        if (cmd == "ping") {
            const int count = (argc >= 4) ? std::stoi(argv[3]) : 4;
            const auto stats = netlab::diag::runPing(target, count);
            std::cout << "\n--- " << stats.targetIp << " ping statistics ---\n"
                      << stats.transmitted << " packets transmitted, " << stats.received
                      << " received, " << std::fixed << std::setprecision(1) << stats.lossPercent
                      << "% packet loss\n";
            if (stats.received > 0) {
                std::cout << "rtt min/avg/max = " << std::setprecision(3)
                          << stats.minMs << "/" << stats.avgMs << "/" << stats.maxMs << " ms\n";
            }
            return stats.received > 0 ? 0 : 1;
        }
        if (cmd == "trace") {
            const int maxHops = (argc >= 4) ? std::stoi(argv[3]) : 30;
            const auto hops = netlab::diag::runTrace(target, maxHops);
            for (const auto& hop : hops) {
                std::cout << std::setw(2) << hop.ttl << "  ";
                if (!hop.responded) {
                    std::cout << "*\n";
                } else {
                    std::cout << hop.routerIp << "  " << std::fixed << std::setprecision(2)
                              << hop.rttMs << " ms"
                              << (hop.unreachable ? "  !H" : "") << "\n";
                }
            }
            return 0;
        }
        std::cerr << "Unknown subcommand: " << cmd << "\n";
        return 1;
    } catch (const netlab::diag::PermissionDeniedError& ex) {
        std::cerr << "Permission error: " << ex.what() << "\n";
        return 2;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
}
