#pragma once

#include <obskur/app.hpp>

#include "core/clock.hpp"
#include "core/loop.hpp"
#include "platform/window.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace obskur {

struct EngineOptions {
    bool hidden = false;      // create the window hidden (CI, render tests)
    bool verifyClear = false; // read back the first rendered frame and check the clear colour
    bool captureFrames = false; // read back every rendered frame into lastFrame() (render tests)
};

// A solid rectangle drawn right after the clear. Placeholder content for the sandbox and the
// render tests until the sprite renderer exists (M1). pos is the top-left corner and size the
// extent, both in framebuffer pixels with y pointing down.
struct DebugRect {
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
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

    // Called once per fixed step with dt, after the engine's own fixed update. Placeholder for
    // game logic until the scheduler phases exist (§7.3); render tests use it to move content.
    void setFixedUpdateHook(std::function<void(double)> hook) {
        fixedUpdateHook_ = std::move(hook);
    }

    // Rectangles drawn after the clear, in order, every frame.
    std::vector<DebugRect>& debugRects() { return debugRects_; }

    // The last rendered frame, read back before present when EngineOptions::captureFrames is
    // set: framebuffer-sized RGBA8, rows top to bottom, alpha forced to 255 (the default
    // framebuffer's alpha is not guaranteed to be kept). Empty otherwise.
    const assets::Image& lastFrame() const { return lastFrame_; }

    glm::ivec2 framebufferSize() const { return window_->pixelSize(); }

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
    std::function<void(double)> fixedUpdateHook_;
    std::vector<DebugRect> debugRects_;
    assets::Image lastFrame_;
};

} // namespace obskur
