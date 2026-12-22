#pragma once

#include "core/clock.hpp"

#include <cstdint>
#include <limits>
#include <utility>

namespace obskur {

// Invalid durations fall back independently to the defaults. The step
// must exceed the clock tolerance, and a zero frame clamp freezes time.
struct LoopDesc {
    double fixedDt = 1.0 / 60.0;  // seconds per fixed simulation step
    double maxFrameDt = 0.25;     // real time per tick is clamped to this (no spiral of death)
};

struct TickResult {
    double realDt = 0.0; // measured real time since the last tick, after the clamp
    int steps = 0;       // fixed steps run during this tick
    double alpha = 0.0;  // interpolation factor between the previous and current step, [0, 1)
};

// The fixed-step loop (ARCHITECTURE.md §7.1).
//
//   realDt = clamp(now − last, 0, maxFrameDt)
//   acc   += realDt · timeScale
//   while acc ≥ dt: fixedStep(dt); acc −= dt
//   alpha  = acc / dt
//
// Simulation always advances in whole steps of fixedDt, so it is deterministic for a given
// sequence of steps no matter how fast frames arrive. Rendering interpolates with alpha.
class Loop {
public:
    // Time that counts as a whole step even though it is up to this much short of one: the
    // clock's 1 ns resolution. It keeps step counts stable when frame times are exact
    // fractions of fixedDt (two 1/120 s frames give one step), despite rounding.
    static constexpr double kStepToleranceSeconds = 1e-9;

    // The clock must outlive the loop. Time is measured from construction (or reset()).
    explicit Loop(const Clock& clock, LoopDesc desc = {});

    // Measures elapsed real time and runs as many fixed steps as the accumulator holds.
    // A scaled frame that cannot fit the step counter leaves the accumulator unchanged.
    // fixedStep is called as fixedStep(double dt) once per step.
    template <class StepFn>
    TickResult tick(StepFn&& fixedStep) {
        TickResult result;
        result.realDt = accumulate();
        // Even at the count limit, rounding in repeated subtractions must
        // never let the signed step count overflow.
        while (acc_ + kStepToleranceSeconds >= desc_.fixedDt &&
               result.steps < std::numeric_limits<int>::max()) {
            fixedStep(desc_.fixedDt);
            acc_ -= desc_.fixedDt;
            ++result.steps;
            ++stepCount_;
        }
        if (acc_ < 0.0) acc_ = 0.0; // a step taken within the tolerance leaves no debt
        lastSteps_ = result.steps;
        result.alpha = alpha();
        return result;
    }

    // Runs exactly n fixed steps now, without reading the clock or touching the accumulator.
    // Engine::step(n) uses this for tests and replays.
    template <class StepFn>
    void step(int n, StepFn&& fixedStep) {
        for (int i = 0; i < n; ++i) {
            fixedStep(desc_.fixedDt);
            ++stepCount_;
        }
    }

    // Forgets the accumulated time and restarts measuring from now, for example after a
    // long load that should not be simulated.
    void reset();

    // Simulation speed. 1 is real time, 0 pauses, 0.5 is slow motion. Negative and nonfinite
    // values are stored as 0.
    void setTimeScale(double scale);
    double timeScale() const { return timeScale_; }

    double fixedDt() const { return desc_.fixedDt; }
    double maxFrameDt() const { return desc_.maxFrameDt; }
    double accumulator() const { return acc_; }
    double alpha() const;
    std::uint64_t stepCount() const { return stepCount_; }
    int stepsLastTick() const { return lastSteps_; }

private:
    // Reads the clock, clamps the real time, scales it into the accumulator, returns realDt.
    double accumulate();

    const Clock* clock_;
    LoopDesc desc_;
    std::uint64_t lastNs_ = 0;
    double acc_ = 0.0;
    double timeScale_ = 1.0;
    std::uint64_t stepCount_ = 0;
    int lastSteps_ = 0;
};

} // namespace obskur
