#include "core/clock.hpp"
#include "core/loop.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using obskur::Loop;
using obskur::ManualClock;
using obskur::TickResult;

namespace {

constexpr double kDt = 1.0 / 60.0;

// Ticks the loop and records the dt passed to every fixed step.
struct Harness {
    ManualClock clock{1'000'000'000}; // start away from 0 so a backwards jump is possible
    Loop loop{clock};
    std::vector<double> stepDts;

    TickResult tick(double seconds) {
        clock.advance(seconds);
        return loop.tick([this](double dt) { stepDts.push_back(dt); });
    }
};

} // namespace

TEST_CASE("Loop defaults to a 1/60 s step and a 250 ms clamp") {
    const ManualClock clock;
    const Loop loop(clock);
    CHECK(loop.fixedDt() == doctest::Approx(kDt));
    CHECK(loop.maxFrameDt() == doctest::Approx(0.25));
    CHECK(loop.timeScale() == doctest::Approx(1.0));
    CHECK(loop.stepCount() == 0);
    CHECK(loop.alpha() == doctest::Approx(0.0));
}

TEST_CASE("Loop runs no step when no time has passed") {
    Harness h;
    const TickResult r = h.tick(0.0);
    CHECK(r.steps == 0);
    CHECK(r.realDt == doctest::Approx(0.0));
    CHECK(r.alpha == doctest::Approx(0.0));
    CHECK(h.stepDts.empty());
}

TEST_CASE("Loop step counts follow the elapsed real time") {
    Harness h;

    SUBCASE("one frame of exactly one step") {
        CHECK(h.tick(kDt).steps == 1);
    }
    SUBCASE("several steps in one frame") {
        CHECK(h.tick(3 * kDt).steps == 3);
    }
    SUBCASE("a fraction of a step carries over to the next frame") {
        CHECK(h.tick(0.4 * kDt).steps == 0);
        CHECK(h.tick(0.4 * kDt).steps == 0);
        CHECK(h.tick(0.4 * kDt).steps == 1);
    }
    SUBCASE("two 120 Hz frames make one step") {
        CHECK(h.tick(1.0 / 120.0).steps == 0);
        CHECK(h.tick(1.0 / 120.0).steps == 1);
        CHECK(h.tick(1.0 / 120.0).steps == 0);
        CHECK(h.tick(1.0 / 120.0).steps == 1);
    }
    SUBCASE("a 30 Hz display runs two steps per frame") {
        for (int i = 0; i < 30; ++i) CHECK(h.tick(1.0 / 30.0).steps == 2);
    }
    SUBCASE("one second of 60 Hz frames is 60 steps") {
        for (int i = 0; i < 60; ++i) CHECK(h.tick(kDt).steps == 1);
        CHECK(h.loop.stepCount() == 60);
    }

    for (const double dt : h.stepDts) CHECK(dt == kDt); // always the exact fixed step
    CHECK(h.loop.stepCount() == h.stepDts.size());
}

TEST_CASE("Loop total steps match total time over uneven frames") {
    Harness h;
    double total = 0.0;
    int steps = 0;
    const double frames[] = {0.010, 0.023, 0.0167, 0.005, 0.031, 0.0, 0.012};
    for (int i = 0; i < 700; ++i) {
        const double f = frames[i % 7];
        total += f;
        steps += h.tick(f).steps;
    }
    CHECK(steps == static_cast<int>(std::floor(total / kDt)));
    CHECK(h.loop.stepCount() == static_cast<std::uint64_t>(steps));
}

TEST_CASE("Loop clamps a long frame to 250 ms") {
    Harness h;

    SUBCASE("a one-second hitch runs only 250 ms of steps") {
        const TickResult r = h.tick(1.0);
        CHECK(r.realDt == doctest::Approx(0.25));
        CHECK(r.steps == 15);
    }
    SUBCASE("a ten-minute stall (a debugger break) is still 250 ms") {
        const TickResult r = h.tick(600.0);
        CHECK(r.realDt == doctest::Approx(0.25));
        CHECK(r.steps == 15);
    }
    SUBCASE("a frame just under the clamp is not clamped") {
        const TickResult r = h.tick(0.2);
        CHECK(r.realDt == doctest::Approx(0.2));
        CHECK(r.steps == 12);
    }
    SUBCASE("the clamp applies before the time scale") {
        h.loop.setTimeScale(2.0);
        const TickResult r = h.tick(1.0);
        CHECK(r.realDt == doctest::Approx(0.25));
        CHECK(r.steps == 30);
    }

    // The next normal frame at normal speed is back to one step.
    h.loop.setTimeScale(1.0);
    CHECK(h.tick(kDt).steps == 1);
}

TEST_CASE("Loop treats a clock that goes backwards as no time") {
    Harness h;
    h.tick(0.5 * kDt);
    h.clock.setNs(0);
    const TickResult r = h.loop.tick([](double) {});
    CHECK(r.realDt == doctest::Approx(0.0));
    CHECK(r.steps == 0);
    CHECK(r.alpha == doctest::Approx(0.5));
    // Time is measured from the new reading on.
    CHECK(h.tick(0.5 * kDt).steps == 1);
}

TEST_CASE("Loop alpha is the leftover fraction of a step") {
    Harness h;

    SUBCASE("half a step") {
        CHECK(h.tick(0.5 * kDt).alpha == doctest::Approx(0.5));
    }
    SUBCASE("two and a quarter steps") {
        const TickResult r = h.tick(2.25 * kDt);
        CHECK(r.steps == 2);
        CHECK(r.alpha == doctest::Approx(0.25));
        CHECK(h.loop.alpha() == doctest::Approx(0.25));
        CHECK(h.loop.accumulator() == doctest::Approx(0.25 * kDt));
    }
    SUBCASE("accumulates across frames and wraps after a step") {
        CHECK(h.tick(0.3 * kDt).alpha == doctest::Approx(0.3));
        CHECK(h.tick(0.3 * kDt).alpha == doctest::Approx(0.6));
        const TickResult r = h.tick(0.6 * kDt);
        CHECK(r.steps == 1);
        CHECK(r.alpha == doctest::Approx(0.2));
    }
    SUBCASE("stays in [0, 1) for irregular frame times") {
        std::uint32_t seed = 12345;
        for (int i = 0; i < 1000; ++i) {
            seed = seed * 1664525u + 1013904223u; // LCG: deterministic pseudo-random frames
            const double frame = static_cast<double>(seed >> 8) / double(1u << 24) * 0.05;
            const TickResult r = h.tick(frame);
            CHECK(r.alpha >= 0.0);
            CHECK(r.alpha < 1.0);
        }
    }
}

TEST_CASE("Loop time scale speeds up, slows down and pauses the simulation") {
    Harness h;

    SUBCASE("half speed needs two frames per step") {
        h.loop.setTimeScale(0.5);
        CHECK(h.tick(kDt).steps == 0);
        CHECK(h.tick(kDt).alpha == doctest::Approx(0.0));
        CHECK(h.loop.stepCount() == 1);
    }
    SUBCASE("double speed runs two steps per frame") {
        h.loop.setTimeScale(2.0);
        CHECK(h.tick(kDt).steps == 2);
    }
    SUBCASE("zero pauses and keeps alpha where it was") {
        h.tick(0.5 * kDt);
        h.loop.setTimeScale(0.0);
        for (int i = 0; i < 10; ++i) {
            const TickResult r = h.tick(kDt);
            CHECK(r.steps == 0);
            CHECK(r.alpha == doctest::Approx(0.5));
        }
        h.loop.setTimeScale(1.0);
        CHECK(h.tick(0.5 * kDt).steps == 1);
    }
    SUBCASE("negative and NaN scales are stored as zero") {
        h.loop.setTimeScale(-1.0);
        CHECK(h.loop.timeScale() == 0.0);
        h.loop.setTimeScale(std::numeric_limits<double>::quiet_NaN());
        CHECK(h.loop.timeScale() == 0.0);
        CHECK(h.tick(1.0).steps == 0);
    }
}

TEST_CASE("Loop::step runs exactly n steps without reading the clock") {
    Harness h;
    h.tick(0.5 * kDt);
    h.clock.advance(10.0); // ignored by step()

    h.loop.step(7, [&h](double dt) { h.stepDts.push_back(dt); });
    CHECK(h.stepDts.size() == 7);
    CHECK(h.loop.stepCount() == 7);
    for (const double dt : h.stepDts) CHECK(dt == kDt);
    CHECK(h.loop.alpha() == doctest::Approx(0.5)); // accumulator untouched

    h.loop.step(0, [&h](double dt) { h.stepDts.push_back(dt); });
    CHECK(h.loop.stepCount() == 7);
}

TEST_CASE("Loop::reset drops accumulated time") {
    Harness h;
    h.tick(0.9 * kDt);
    h.clock.advance(0.2); // a long load that should not be simulated
    h.loop.reset();
    CHECK(h.loop.accumulator() == doctest::Approx(0.0));
    CHECK(h.tick(0.5 * kDt).steps == 0);
}

TEST_CASE("Loop honours a custom step and clamp") {
    ManualClock clock;
    Loop loop(clock, {.fixedDt = 0.01, .maxFrameDt = 0.05});
    clock.advance(1.0);
    const TickResult r = loop.tick([](double dt) { CHECK(dt == 0.01); });
    CHECK(r.realDt == doctest::Approx(0.05));
    CHECK(r.steps == 5);
}

TEST_CASE("ManualClock advances in nanoseconds and ignores negative durations") {
    ManualClock clock(5);
    clock.advance(1.5e-6);
    CHECK(clock.nowNs() == 1505);
    clock.advance(-1.0);
    clock.advance(std::numeric_limits<double>::quiet_NaN());
    CHECK(clock.nowNs() == 1505);
    clock.advanceNs(10);
    CHECK(clock.nowNs() == 1515);
}

TEST_CASE("SteadyClock never goes backwards") {
    const obskur::SteadyClock clock;
    const std::uint64_t a = clock.nowNs();
    const std::uint64_t b = clock.nowNs();
    CHECK(b >= a);
}

TEST_CASE("Loop replaces invalid configuration fields independently") {
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double bad : {-1.0, 0.0, 1e-12, Loop::kStepToleranceSeconds, inf, nan}) {
        CAPTURE(bad);
        ManualClock clock;
        Loop loop(clock, {.fixedDt = bad, .maxFrameDt = 0.125});
        REQUIRE(loop.fixedDt() == kDt);
        CHECK(loop.maxFrameDt() == 0.125);
        CHECK(loop.tick([](double) { FAIL("unexpected step"); }).steps == 0);
        clock.advance(kDt);
        CHECK(loop.tick([](double dt) { CHECK(dt == kDt); }).steps == 1);
    }
    for (double bad : {-1.0, inf, nan}) {
        ManualClock clock;
        Loop loop(clock, {.fixedDt = 0.01, .maxFrameDt = bad});
        CHECK(loop.fixedDt() == 0.01);
        CHECK(loop.maxFrameDt() == 0.25);
    }
    ManualClock clock;
    Loop frozen(clock, {.maxFrameDt = 0.0});
    clock.advance(1.0);
    CHECK(frozen.tick([](double) { FAIL("zero clamp"); }).steps == 0);
}

TEST_CASE("Loop ignores unrepresentable catch-up and preserves fractional time") {
    ManualClock clock;
    Loop loop(clock);
    clock.advance(kDt * 0.5);
    REQUIRE(loop.tick([](double) {}).steps == 0);
    const auto remainder = loop.accumulator();
    for (double scale :
         {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::max(), 1e10}) {
        loop.setTimeScale(scale);
        if (!std::isfinite(scale)) CHECK(loop.timeScale() == 0.0);
        clock.advance(0.25);
        const auto tick = loop.tick([](double) { FAIL("unrepresentable catch-up"); });
        CHECK(tick.realDt == 0.25);
        CHECK(tick.steps == 0);
        CHECK(loop.accumulator() == remainder);
        CHECK(tick.alpha == doctest::Approx(0.5));
    }
    loop.setTimeScale(1.0);
    clock.advance(kDt * 0.5);
    CHECK(loop.tick([](double) {}).steps == 1);

    Loop overflow(clock, {.maxFrameDt = 2.0});
    overflow.setTimeScale(std::numeric_limits<double>::max());
    clock.advance(2.0);
    CHECK(overflow.tick([](double) { FAIL("infinite scaled time"); }).steps == 0);
    CHECK(overflow.accumulator() == 0.0);
}

TEST_CASE("ManualClock ignores nonfinite and unrepresentable advances without wrapping") {
    ManualClock clock(17);
    for (double bad :
         {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::max(), 2e10}) {
        clock.advance(bad);
        CHECK(clock.nowNs() == 17);
    }
    clock.advance(1e10); // larger than the largest signed nanosecond duration
    CHECK(clock.nowNs() == 10'000'000'000'000'000'017ULL);
    const auto max = std::numeric_limits<std::uint64_t>::max();
    clock.setNs(max - 1);
    clock.advance(2e-9);
    CHECK(clock.nowNs() == max - 1);
    clock.advanceNs(2);
    CHECK(clock.nowNs() == max - 1);
    clock.advance(1e-9);
    CHECK(clock.nowNs() == max);
}
