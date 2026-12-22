#include "core/clock.hpp"

#include <chrono>
#include <cmath>
#include <limits>

namespace obskur {

std::uint64_t SteadyClock::nowNs() const {
    const auto since = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(since).count());
}

void ManualClock::advanceNs(std::uint64_t ns) {
    if (ns <= std::numeric_limits<std::uint64_t>::max() - now_) now_ += ns;
}

void ManualClock::advance(double seconds) {
    if (!(seconds > 0.0)) return;
    // Round in floating point. The signed result of llround cannot span
    // the whole clock, and the upper bound 2^64 is exactly representable.
    const double ns = std::round(seconds * 1e9);
    if (ns < 0x1p64) advanceNs(static_cast<std::uint64_t>(ns));
}

} // namespace obskur
