#pragma once

#include <obskur/app.hpp>

#include "core/clock.hpp"
#include "core/loop.hpp"
#include "platform/window.hpp"

#include <cstdint>
#include <memory>

namespace obskur {

struct EngineOptions {
    bool hidden = false;      // create the window hidden (CI, render tests)
    bool verifyClear = false; // read back the first rendered frame and check the clear colour
};

// The engine facade (ARCHITECTURE.md §6.1, §7.1): owns the window, the clock and the
// fixed-step loop, and drives simulation and rendering once per displayed frame.
class Engine {
public:
    // Creates the window and GL context. SDL video must be initialised. Returns nullptr and
    // logs the reason on failure.
    static std::unique_ptr<Engine> create(const AppDesc& desc, const EngineOptions& options);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // One displayed frame: measures real time, runs the fixed steps it covers, renders with
    // the interpolation alpha and presents. Returns false if a frame check failed.
    bool tick();

    // Advances exactly n fixed steps, renders once and presents, independent of real time.
    // Rendering uses alpha = 1, the state right after the last step, so the image depends only
    // on n. Tests and replays use it.
    bool step(int n);

    Loop& loop() { return loop_; }
    const Loop& loop() const { return loop_; }
    std::uint64_t frameCount() const { return frames_; }

private:
    Engine(const AppDesc& desc, const EngineOptions& options,
           std::unique_ptr<platform::Window> window);

    void fixedUpdate(double dt);
    bool renderAndPresent(double alpha);

    AppDesc desc_;
    EngineOptions options_;
    std::unique_ptr<platform::Window> window_;
    SteadyClock clock_;
    Loop loop_;
    std::uint64_t frames_ = 0;
};

} // namespace obskur
