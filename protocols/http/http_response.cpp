#include "http_types.hpp"

#include <sstream>

namespace netlab::http {

std::string defaultStatusText(int code) {
    switch (code) {
        case 200: return "OK";
        case 201: return "Created";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        default: return "Unknown";
    }
}

std::string mimeTypeForPath(const std::string& path) {
    const auto dot = path.rfind('.');
    if (dot == std::string::npos) return "application/octet-stream";
    const std::string ext = path.substr(dot);
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js") return "application/javascript; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".txt") return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

std::string HttpResponse::serialize() const {
    std::ostringstream out;
    const std::string reason = statusText.empty() ? defaultStatusText(statusCode) : statusText;
    out << "HTTP/1.1 " << statusCode << " " << reason << "\r\n";

    bool hasContentLength = false;
    for (const auto& [k, v] : headers) {
        if (k == "Content-Length" || k == "content-length") hasContentLength = true;
        out << k << ": " << v << "\r\n";
    }
    if (!hasContentLength) {
        out << "Content-Length: " << body.size() << "\r\n";
    }
    out << "\r\n" << body;
    return out.str();
}

}  // namespace netlab::http
