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

// Creates a hidden, frame-capturing engine, or fails the current test with the reason.
inline std::unique_ptr<Engine> makeRenderEngine(glm::vec4 clearColor) {
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_Init(SDL_INIT_VIDEO)) {
        FAIL("SDL_Init(SDL_INIT_VIDEO) failed: " << std::string(SDL_GetError())
                                                 << " (render tests need a display; use xvfb-run)");
    }
    const AppDesc desc{
        .title = "obskur_render_tests",
        .window = {.width = kFrameWidth, .height = kFrameHeight},
        .clearColor = clearColor,
    };
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
    REQUIRE_MESSAGE(engine != nullptr, "could not create a window with a GL 3.3 core context");
    return engine;
}

} // namespace obskur::test
