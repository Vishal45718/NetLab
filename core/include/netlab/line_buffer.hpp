#pragma once
#include <cstddef>
#include <string>

namespace netlab {

// Rebuilds '\n'-terminated messages from a TCP byte stream.
class LineBuffer {
public:
    enum class Result { Line, NeedMore, TooLong };

    explicit LineBuffer(std::size_t maxLine) : maxLine_(maxLine) {}
    void append(const char* data, std::size_t size) { data_.append(data, size); }
    // Extracts the next line without its "\n" or "\r\n". The limit excludes the terminator.
    Result next(std::string& line);

private:
    std::size_t maxLine_;
    std::string data_;
};

}  // namespace netlab
