#include "core/loop.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace obskur {

Loop::Loop(const Clock& clock, LoopDesc desc) : clock_(&clock), desc_(desc) {
    if (!std::isfinite(desc_.fixedDt) || desc_.fixedDt <= kStepToleranceSeconds)
        desc_.fixedDt = LoopDesc{}.fixedDt;
    if (!std::isfinite(desc_.maxFrameDt) || desc_.maxFrameDt < 0.0)
        desc_.maxFrameDt = LoopDesc{}.maxFrameDt;
    lastNs_ = clock_->nowNs();
}

void Loop::reset() {
    lastNs_ = clock_->nowNs();
    acc_ = 0.0;
}

void Loop::setTimeScale(double scale) {
    timeScale_ = std::isfinite(scale) && scale > 0.0 ? scale : 0.0;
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
    // An extreme scale can overflow the count or make subtracting one
    // step ineffective. Keep the prior fraction and allow a later tick to recover.
    const double next = acc_ + realDt * timeScale_;
    if (std::isfinite(next) && next / desc_.fixedDt < std::numeric_limits<int>::max()) acc_ = next;
    return realDt;
}

} // namespace obskur
