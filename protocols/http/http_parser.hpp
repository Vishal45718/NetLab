#pragma once

#include "http_types.hpp"

#include <string>

namespace netlab::http {

enum class ParseStatus {
    Incomplete,
    Complete,
    BadRequest,
    PayloadTooLarge,
};

struct ParseResult {
    ParseStatus status = ParseStatus::Incomplete;
    HttpRequest request;
    std::size_t bytesConsumed = 0;
};

// Parses one HTTP/1.1 request from `buffer` (which may contain partial or extra bytes).
ParseResult parseHttpRequest(const std::string& buffer);

}  // namespace netlab::http
