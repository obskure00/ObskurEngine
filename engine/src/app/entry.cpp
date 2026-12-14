// SDL3 main callbacks (ARCHITECTURE.md §7.1). The game supplies obskurMain().
//
// Engine command-line options, removed before obskurMain() sees the arguments:
//   --frames N       quit after N rendered frames (CI smoke runs)
//   --hidden         create the window hidden
//   --verify-clear   read back the cleared frame and fail if it differs from AppDesc::clearColor

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <obskur/app.hpp>

#include "core/log.hpp"
#include "gfx/device.hpp"
#include "platform/window.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <vector>

namespace {

struct EngineOptions {
    long long maxFrames = -1;
    bool hidden = false;
    bool verifyClear = false;
};

struct AppState {
    obskur::AppDesc desc;
    EngineOptions options;
    std::unique_ptr<obskur::platform::Window> window;
    long long frame = 0;
};

// Splits engine options out of argv. Returns false on a malformed option.
bool parseArgs(int argc, char** argv, EngineOptions& options, std::vector<char*>& rest) {
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--hidden") {
            options.hidden = true;
        } else if (arg == "--verify-clear") {
            options.verifyClear = true;
        } else if (arg == "--frames") {
            if (i + 1 >= argc) return false;
            const std::string_view value = argv[++i];
            const auto [end, ec] =
                std::from_chars(value.data(), value.data() + value.size(), options.maxFrames);
            if (ec != std::errc{} || end != value.data() + value.size() || options.maxFrames < 1)
                return false;
        } else {
            rest.push_back(argv[i]);
        }
    }
    return true;
}

std::uint8_t toUnorm8(float v) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

bool verifyClear(const AppState& state) {
    const glm::ivec2 size = state.window->pixelSize();
    const glm::u8vec4 got = obskur::gfx::readPixel(size.x / 2, size.y / 2);
    const glm::vec4& c = state.desc.clearColor;
    const glm::u8vec4 want{toUnorm8(c.r), toUnorm8(c.g), toUnorm8(c.b), toUnorm8(c.a)};
    for (int i = 0; i < 3; ++i) { // alpha of the default framebuffer is not guaranteed to be kept
        if (std::abs(int(got[i]) - int(want[i])) > 1) {
            obskur::log::error("clear check failed: got {} {} {} {}, want {} {} {} {}", got.r,
                               got.g, got.b, got.a, want.r, want.g, want.b, want.a);
            return false;
        }
    }
    obskur::log::info("clear check passed: {} {} {}", got.r, got.g, got.b);
    return true;
}

} // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
    auto state = std::make_unique<AppState>();

    std::vector<char*> rest;
    if (!parseArgs(argc, argv, state->options, rest)) {
        obskur::log::error("usage: [--frames N] [--hidden] [--verify-clear] [game options]");
        return SDL_APP_FAILURE;
    }
    state->desc = obskurMain(std::span<char*>(rest));

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        obskur::log::error("SDL_Init failed: {}", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    state->window = obskur::platform::Window::create({
        .title = state->desc.title,
        .width = state->desc.window.width,
        .height = state->desc.window.height,
        .hidden = state->options.hidden,
        .vsync = true,
    });
    if (!state->window || !obskur::gfx::init(obskur::platform::Window::glLoader())) {
        return SDL_APP_FAILURE;
    }

    *appstate = state.release();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* /*appstate*/, SDL_Event* event) {
    switch (event->type) {
    case SDL_EVENT_QUIT:
        return SDL_APP_SUCCESS;
    case SDL_EVENT_KEY_DOWN:
        if (event->key.key == SDLK_ESCAPE) return SDL_APP_SUCCESS;
        break;
    default:
        break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto& state = *static_cast<AppState*>(appstate);

    obskur::gfx::setViewport(state.window->pixelSize());
    obskur::gfx::clear(state.desc.clearColor);

    if (state.options.verifyClear && state.frame == 0 && !verifyClear(state)) {
        return SDL_APP_FAILURE;
    }

    state.window->swap();
    ++state.frame;

    if (state.options.maxFrames > 0 && state.frame >= state.options.maxFrames) {
        obskur::log::info("rendered {} frames, exiting", state.frame);
        return SDL_APP_SUCCESS;
    }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult /*result*/) {
    delete static_cast<AppState*>(appstate); // window and GL context go before SDL_Quit
}
