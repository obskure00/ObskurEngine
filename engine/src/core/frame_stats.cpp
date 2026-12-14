#include "core/frame_stats.hpp"

#include <algorithm>

namespace obskur {

void FrameStats::record(double frameSeconds, int steps) {
    // !(x > 0) is true for NaN as well as for zero and negative values.
    const Frame frame{.seconds = !(frameSeconds > 0.0) ? 0.0 : frameSeconds,
                      .steps = std::max(steps, 0)};
    if (size_ < kCapacity) {
        frames_[index(size_)] = frame;
        ++size_;
    } else {
        frames_[head_] = frame; // overwrite the oldest
        head_ = (head_ + 1) % kCapacity;
    }
    ++total_;
}

void FrameStats::clear() {
    head_ = 0;
    size_ = 0;
    total_ = 0;
}

double FrameStats::fps() const {
    const std::size_t n = std::min(size_, kFpsWindow);
    double seconds = 0.0;
    for (std::size_t i = size_ - n; i < size_; ++i) seconds += frameSeconds(i);
    return seconds > 0.0 ? static_cast<double>(n) / seconds : 0.0;
}

double FrameStats::averageFrameSeconds() const {
    if (empty()) return 0.0;
    double seconds = 0.0;
    for (std::size_t i = 0; i < size_; ++i) seconds += frameSeconds(i);
    return seconds / static_cast<double>(size_);
}

double FrameStats::maxFrameSeconds() const {
    double result = 0.0;
    for (std::size_t i = 0; i < size_; ++i) result = std::max(result, frameSeconds(i));
    return result;
}

int FrameStats::maxSteps() const {
    int result = 0;
    for (std::size_t i = 0; i < size_; ++i) result = std::max(result, steps(i));
    return result;
}

} // namespace obskur
