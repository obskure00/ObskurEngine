#pragma once

#include <cstdint>

namespace obskur {

// A monotonic time source in nanoseconds. The loop reads time only through this
// interface, so tests and replays can drive it with a ManualClock (§7.1, §18.2).
class Clock {
public:
    virtual ~Clock() = default;
    virtual std::uint64_t nowNs() const = 0;
};

// The real clock: std::chrono::steady_clock.
class SteadyClock final : public Clock {
public:
    std::uint64_t nowNs() const override;
};

// A clock that moves only when told to. Used by unit tests, and by replays.
class ManualClock final : public Clock {
public:
    explicit ManualClock(std::uint64_t startNs = 0) : now_(startNs) {}

    std::uint64_t nowNs() const override { return now_; }

    void setNs(std::uint64_t ns) { now_ = ns; }
    // Both advance functions ignore requests that would wrap the clock.
    void advanceNs(std::uint64_t ns);
    // Advances by a duration in seconds, rounded to the nearest nanosecond.
    // Negative and nonfinite durations are ignored.
    void advance(double seconds);

private:
    std::uint64_t now_;
};

} // namespace obskur
