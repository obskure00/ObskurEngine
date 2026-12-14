#include "core/frame_stats.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <limits>

using obskur::FrameStats;

TEST_CASE("FrameStats starts empty") {
    const FrameStats stats;
    CHECK(stats.empty());
    CHECK(stats.size() == 0);
    CHECK(stats.totalFrames() == 0);
    CHECK(stats.fps() == 0.0);
    CHECK(stats.averageFrameSeconds() == 0.0);
    CHECK(stats.maxFrameSeconds() == 0.0);
    CHECK(stats.maxSteps() == 0);
    CHECK(stats.lastFrameSeconds() == 0.0);
    CHECK(stats.lastSteps() == 0);
}

TEST_CASE("FrameStats records frames oldest first") {
    FrameStats stats;
    stats.record(0.010, 0);
    stats.record(0.020, 1);
    stats.record(0.030, 2);

    REQUIRE(stats.size() == 3);
    CHECK(stats.frameSeconds(0) == doctest::Approx(0.010));
    CHECK(stats.frameSeconds(2) == doctest::Approx(0.030));
    CHECK(stats.steps(0) == 0);
    CHECK(stats.steps(1) == 1);
    CHECK(stats.lastFrameSeconds() == doctest::Approx(0.030));
    CHECK(stats.lastSteps() == 2);
    CHECK(stats.averageFrameSeconds() == doctest::Approx(0.020));
    CHECK(stats.maxFrameSeconds() == doctest::Approx(0.030));
    CHECK(stats.maxSteps() == 2);
}

TEST_CASE("FrameStats fps is frames over their total time") {
    FrameStats stats;
    for (int i = 0; i < 10; ++i) stats.record(1.0 / 60.0, 1);
    CHECK(stats.fps() == doctest::Approx(60.0));

    // A steady 120 Hz pushes the 60 Hz frames out of the FPS window.
    for (std::size_t i = 0; i < FrameStats::kFpsWindow; ++i) stats.record(1.0 / 120.0, 0);
    CHECK(stats.fps() == doctest::Approx(120.0));
    // The history still holds the older frames.
    CHECK(stats.maxFrameSeconds() == doctest::Approx(1.0 / 60.0));
}

TEST_CASE("FrameStats keeps the last kCapacity frames") {
    FrameStats stats;
    const std::size_t extra = 15;
    for (std::size_t i = 0; i < FrameStats::kCapacity + extra; ++i) {
        stats.record(static_cast<double>(i) * 0.001, static_cast<int>(i % 4));
    }
    CHECK(stats.size() == FrameStats::kCapacity);
    CHECK(stats.totalFrames() == FrameStats::kCapacity + extra);
    // The oldest frames fell out; the history starts at frame `extra`.
    CHECK(stats.frameSeconds(0) == doctest::Approx(static_cast<double>(extra) * 0.001));
    CHECK(stats.lastFrameSeconds() ==
          doctest::Approx(static_cast<double>(FrameStats::kCapacity + extra - 1) * 0.001));
    CHECK(stats.steps(0) == static_cast<int>(extra % 4));
}

TEST_CASE("FrameStats sanitises bad input") {
    FrameStats stats;
    stats.record(-1.0, -3);
    stats.record(std::numeric_limits<double>::quiet_NaN(), 2);
    CHECK(stats.frameSeconds(0) == 0.0);
    CHECK(stats.steps(0) == 0);
    CHECK(stats.frameSeconds(1) == 0.0);
    CHECK(stats.fps() == 0.0); // zero total time, no division by zero
}

TEST_CASE("FrameStats clear forgets everything") {
    FrameStats stats;
    for (int i = 0; i < 5; ++i) stats.record(0.016, 1);
    stats.clear();
    CHECK(stats.empty());
    CHECK(stats.totalFrames() == 0);
    stats.record(0.5, 3);
    CHECK(stats.size() == 1);
    CHECK(stats.lastSteps() == 3);
}
