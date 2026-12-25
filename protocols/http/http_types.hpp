#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

namespace netlab::http {

inline constexpr std::size_t kMaxHeaderBytes = 8 * 1024;       // 8 KiB
inline constexpr std::size_t kMaxBodyBytes = 1024 * 1024;      // 1 MiB

struct HttpRequest {
    std::string method;
    std::string target;
    std::string version;
    std::unordered_map<std::string, std::string> headers;  // lowercased keys
    std::string body;

    std::string header(const std::string& lowerName) const;
};

struct HttpResponse {
    int statusCode = 200;
    std::string statusText = "OK";
    std::unordered_map<std::string, std::string> headers;
    std::string body;

    std::string serialize() const;
};

std::string defaultStatusText(int code);
std::string mimeTypeForPath(const std::string& path);

}  // namespace netlab::http
