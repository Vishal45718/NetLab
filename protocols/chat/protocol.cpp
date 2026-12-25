#include "protocol.hpp"

namespace netlab::chat {

Command parseCommand(const std::string& line) {
    if (line.empty()) return {CommandType::Empty, ""};
    if (line.front() != '/') return {CommandType::Message, line};
    const std::size_t space = line.find(' ');
    const std::string name = line.substr(0, space);
    const std::string arg = space == std::string::npos ? "" : line.substr(space + 1);
    if (name == "/nick") return {CommandType::Nick, arg};
    if (name == "/who" && arg.empty()) return {CommandType::Who, ""};
    if (name == "/quit" && arg.empty()) return {CommandType::Quit, ""};
    if (name == "/help" && arg.empty()) return {CommandType::Help, ""};
    return {CommandType::Unknown, name};
}

bool isValidNick(const std::string& nick) {
    if (nick.empty() || nick.size() > 20) return false;
    for (const char c : nick) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

std::string sanitize(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '\t' || (byte >= 0x20 && byte != 0x7f)) out += c;
    }
    return out;
}

}  // namespace netlab::chat
