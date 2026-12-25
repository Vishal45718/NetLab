#include "netlab/logger.hpp"

#include <ctime>
#include <iostream>

namespace netlab {
namespace {
LogLevel threshold = LogLevel::Info;
}

void setLogLevel(LogLevel level) { threshold = level; }

void log(LogLevel level, const std::string& message) {
    if (level < threshold) return;
    static const char* const names[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", &utc);
    std::cerr << stamp << ' ' << names[static_cast<int>(level)] << ' ' << message << '\n';
}

}  // namespace netlab
