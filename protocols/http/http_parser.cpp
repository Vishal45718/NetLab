#include "http_parser.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace netlab::http {
namespace {

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
    std::size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t')) --end;
    return s.substr(start, end - start);
}

bool parseContentLength(const std::string& value, std::size_t& out) {
    if (value.empty()) return false;
    const char* end = value.data() + value.size();
    const auto [ptr, ec] = std::from_chars(value.data(), end, out);
    return ec == std::errc() && ptr == end;
}

}  // namespace

std::string HttpRequest::header(const std::string& lowerName) const {
    const auto it = headers.find(lowerName);
    return it == headers.end() ? std::string{} : it->second;
}

ParseResult parseHttpRequest(const std::string& buffer) {
    const std::size_t headerEnd = buffer.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        if (buffer.size() > kMaxHeaderBytes) {
            return {ParseStatus::PayloadTooLarge, {}, 0};
        }
        return {ParseStatus::Incomplete, {}, 0};
    }
    if (headerEnd > kMaxHeaderBytes) {
        return {ParseStatus::PayloadTooLarge, {}, 0};
    }

    const std::string headerBlock = buffer.substr(0, headerEnd);
    const std::size_t lineEnd = headerBlock.find("\r\n");
    const std::string requestLine =
        (lineEnd == std::string::npos) ? headerBlock : headerBlock.substr(0, lineEnd);

    const std::size_t sp1 = requestLine.find(' ');
    const std::size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : requestLine.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos || sp1 == 0 || sp2 == sp1 + 1) {
        return {ParseStatus::BadRequest, {}, 0};
    }

    HttpRequest req;
    req.method = requestLine.substr(0, sp1);
    req.target = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);
    req.version = requestLine.substr(sp2 + 1);
    if (req.version != "HTTP/1.1" && req.version != "HTTP/1.0") {
        return {ParseStatus::BadRequest, {}, 0};
    }

    std::size_t pos = (lineEnd == std::string::npos) ? headerBlock.size() : lineEnd + 2;
    while (pos < headerBlock.size()) {
        const std::size_t next = headerBlock.find("\r\n", pos);
        const std::string line =
            (next == std::string::npos) ? headerBlock.substr(pos) : headerBlock.substr(pos, next - pos);
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0) {
            return {ParseStatus::BadRequest, {}, 0};
        }
        const std::string key = toLower(line.substr(0, colon));
        const std::string val = trim(line.substr(colon + 1));
        if (key == "content-length") {
            const auto existing = req.headers.find(key);
            if (existing != req.headers.end() && existing->second != val) {
                return {ParseStatus::BadRequest, {}, 0};
            }
        }
        req.headers[key] = val;
        if (next == std::string::npos) break;
        pos = next + 2;
    }

    std::size_t contentLength = 0;
    const std::string clHeader = req.header("content-length");
    const std::string teHeader = req.header("transfer-encoding");
    if (!teHeader.empty()) {
        // Conflicting Content-Length + Transfer-Encoding or unsupported chunked encoding
        return {ParseStatus::BadRequest, {}, 0};
    }
    if (!clHeader.empty()) {
        if (!parseContentLength(clHeader, contentLength)) {
            return {ParseStatus::BadRequest, {}, 0};
        }
        if (contentLength > kMaxBodyBytes) {
            return {ParseStatus::PayloadTooLarge, {}, 0};
        }
    }

    const std::size_t bodyStart = headerEnd + 4;
    if (buffer.size() - bodyStart < contentLength) {
        return {ParseStatus::Incomplete, {}, 0};
    }

    req.body = buffer.substr(bodyStart, contentLength);
    return {ParseStatus::Complete, std::move(req), bodyStart + contentLength};
}

}  // namespace netlab::http
