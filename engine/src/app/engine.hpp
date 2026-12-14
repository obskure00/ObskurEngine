#pragma once

#include <obskur/app.hpp>

#include "core/clock.hpp"
#include "core/frame_stats.hpp"
#include "core/loop.hpp"
#include "platform/window.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

union SDL_Event;

namespace obskur {

namespace editor {
class DebugOverlay;
}

struct EngineOptions {
    bool hidden = false;      // create the window hidden (CI, render tests)
    bool verifyClear = false; // read back the first rendered frame and check the clear colour
    bool captureFrames = false; // read back every rendered frame into lastFrame() (render tests)
    bool showOverlay = false;   // start with the F1 debug overlay shown (dev builds only)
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

    // Feeds one SDL event to the engine. In dev builds the editor sees it first: F1 toggles the
    // debug overlay. Returns true when the engine consumed the event, so the game should ignore
    // it.
    bool handleEvent(const SDL_Event& event);

    // The F1 debug overlay (§17): FPS, a frame-time graph and fixed steps per frame. Builds
    // without OBSKUR_EDITOR have no overlay: it is never visible and setOverlayVisible does
    // nothing.
    bool overlayVisible() const;
    void setOverlayVisible(bool visible);
    // Frames the overlay has drawn; always 0 without OBSKUR_EDITOR.
    std::uint64_t overlayFrameCount() const;

    // Real time and fixed steps of the most recent frames.
    const FrameStats& frameStats() const { return frameStats_; }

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

    // Draws the overlay into the current frame when it is visible (dev builds).
    void renderOverlay(double alpha);

    void fixedUpdate(double dt);
    bool renderAndPresent(double alpha, int steps);

    AppDesc desc_;
    EngineOptions options_;
    std::unique_ptr<platform::Window> window_;
#if OBSKUR_EDITOR
    std::unique_ptr<editor::DebugOverlay> overlay_; // declared after window_: destroyed first
#endif
    SteadyClock clock_;
    Loop loop_;
    std::uint64_t frames_ = 0;
    std::uint64_t lastRenderNs_ = 0;
    FrameStats frameStats_;
    std::function<void(double)> fixedUpdateHook_;
    std::vector<DebugRect> debugRects_;
    assets::Image lastFrame_;
};

} // namespace obskur
