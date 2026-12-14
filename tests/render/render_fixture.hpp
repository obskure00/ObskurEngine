#pragma once

// Shared setup for render tests: a hidden window with a GL 3.3 core context that captures
// every frame it renders.

#include <obskur/app.hpp>

#include "app/engine.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <memory>
#include <string>

namespace obskur::test {

// The render-test frame size. Small keeps software rendering and the committed PNGs cheap.
inline constexpr int kFrameWidth = 320;
inline constexpr int kFrameHeight = 180;

struct RenderEngineDesc {
    glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
    glm::ivec2 window{kFrameWidth, kFrameHeight};     // window size in pixels
    glm::ivec2 resolution{kFrameWidth, kFrameHeight}; // low-resolution target (base)
    ScaleMode scaleMode = ScaleMode::IntegerExpand;
    int atlasPageSize = 2048;
};

// Creates a hidden, frame-capturing engine, or fails the current test with the reason. The
// window is exactly the requested size in pixels.
inline std::unique_ptr<Engine> makeRenderEngine(const RenderEngineDesc& d) {
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_Init(SDL_INIT_VIDEO)) {
        FAIL("SDL_Init(SDL_INIT_VIDEO) failed: " << std::string(SDL_GetError())
                                                 << " (render tests need a display; use xvfb-run)");
    }
    const AppDesc desc{
        .title = "obskur_render_tests",
        .window = {.width = d.window.x, .height = d.window.y},
        .clearColor = d.clearColor,
        .render = {.resolution = d.resolution,
                   .scaleMode = d.scaleMode,
                   .atlasPageSize = d.atlasPageSize},
    };
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
    REQUIRE_MESSAGE(engine != nullptr, "could not create a window with a GL 3.3 core context");
    REQUIRE(engine->framebufferSize() == d.window);
    return engine;
}

// The default render-test engine: a kFrameWidth × kFrameHeight target in a window of the same
// size, so the upscale is an identity copy.
inline std::unique_ptr<Engine> makeRenderEngine(glm::vec4 clearColor) {
    return makeRenderEngine(RenderEngineDesc{.clearColor = clearColor});
}

} // namespace obskur::test
