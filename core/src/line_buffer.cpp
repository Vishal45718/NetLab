#include "netlab/line_buffer.hpp"

namespace netlab {

LineBuffer::Result LineBuffer::next(std::string& line) {
    const std::size_t pos = data_.find('\n');
    if (pos == std::string::npos) {
        // One extra byte is allowed: the '\r' of a CRLF that is still in flight.
        const bool pendingCr = !data_.empty() && data_.back() == '\r';
        return data_.size() > maxLine_ + (pendingCr ? 1 : 0) ? Result::TooLong : Result::NeedMore;
    }
    std::size_t length = pos;
    if (length > 0 && data_[length - 1] == '\r') --length;
    if (length > maxLine_) return Result::TooLong;
    line.assign(data_, 0, length);
    data_.erase(0, pos + 1);
    return Result::Line;
}

}  // namespace netlab
