#pragma once
#include <string>

namespace netlab::chat {

enum class CommandType { Message, Nick, Who, Quit, Help, Unknown, Empty };

struct Command {
    CommandType type;
    std::string argument;
};

Command parseCommand(const std::string& line);
// 1-20 characters from [A-Za-z0-9_-].
bool isValidNick(const std::string& nick);
// Removes ASCII control characters (except tab) so peers cannot inject terminal escapes.
std::string sanitize(const std::string& text);

}  // namespace netlab::chat
