#include "core/clock.hpp"

#include <chrono>
#include <cmath>

namespace obskur {

std::uint64_t SteadyClock::nowNs() const {
    const auto since = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(since).count());
}

void ManualClock::advance(double seconds) {
    if (!(seconds > 0.0)) return; // also rejects NaN
    now_ += static_cast<std::uint64_t>(std::llround(seconds * 1e9));
}

} // namespace obskur
