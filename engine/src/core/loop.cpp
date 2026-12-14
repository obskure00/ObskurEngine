#include "core/loop.hpp"

#include <algorithm>

namespace obskur {

Loop::Loop(const Clock& clock, LoopDesc desc) : clock_(&clock), desc_(desc) {
    lastNs_ = clock_->nowNs();
}

void Loop::reset() {
    lastNs_ = clock_->nowNs();
    acc_ = 0.0;
}

void Loop::setTimeScale(double scale) {
    timeScale_ = scale > 0.0 ? scale : 0.0; // also maps NaN to 0
}

double Loop::alpha() const {
    return std::clamp(acc_ / desc_.fixedDt, 0.0, 1.0);
}

double Loop::accumulate() {
    const std::uint64_t now = clock_->nowNs();
    // A clock that went backwards counts as no time passing.
    const std::uint64_t elapsedNs = now > lastNs_ ? now - lastNs_ : 0;
    lastNs_ = now;
    const double realDt = std::min(static_cast<double>(elapsedNs) * 1e-9, desc_.maxFrameDt);
    acc_ += realDt * timeScale_;
    return realDt;
}

} // namespace obskur
