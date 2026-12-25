#pragma once
#include <string>

namespace netlab {

enum class LogLevel { Debug, Info, Warn, Error };

void setLogLevel(LogLevel level);
// Writes "<UTC time> <LEVEL> <message>" to stderr.
void log(LogLevel level, const std::string& message);

}  // namespace netlab
