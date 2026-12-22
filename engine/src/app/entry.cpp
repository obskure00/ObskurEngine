// SDL3 main callbacks (ARCHITECTURE.md §7.1). The game supplies obskurMain().
//
// Engine command-line options, removed before obskurMain() sees the arguments:
//   --frames N       quit after N rendered frames (CI smoke runs)
//   --steps N        advance exactly N fixed steps, render one frame and quit (Engine::step)
//   --hidden         create the window hidden (and open no audio device)
//   --mute           open no audio device
//   --verify-clear   read back the first frame and fail if it differs from AppDesc::clearColor
//   --overlay        start with the F1 debug overlay shown (dev builds; ignored otherwise)
//   --scale-mode M   integer-letterbox, integer-expand or fit (overrides AppDesc::render)
//   --camera-mode M  pixel or smooth (overrides AppDesc::render)
//   --quality NAME   full, soft, balanced or low lighting costs (default full)
//   --resolution WxH the low-resolution target, e.g. 240x135 (overrides AppDesc::render)
//   --playtest-replay FILE  verify a complete input recording (dev builds)
//   --pref-path DIR  keep settings.json and bindings.json in DIR (also with --hidden)

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <obskur/app.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "render/camera.hpp"
#include "render/output_scale.hpp"
#include "sim/scene/state_hash.hpp"

#include <glm/vec2.hpp>

#include <charconv>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace {

struct EntryOptions {
    obskur::EngineOptions engine;
    std::string replay;
    long long maxFrames = -1;
    int steps = -1;
    std::optional<glm::ivec2> resolution;
};

struct AppState {
    EntryOptions options;
    std::unique_ptr<obskur::Engine> engine;
};

template <class T>
bool parsePositive(std::string_view value, T& out) {
    const auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), out);
    return ec == std::errc{} && end == value.data() + value.size() && out >= 1;
}

// "WxH" with both sides in [1, 4096] (render::kMaxTargetSize).
std::optional<glm::ivec2> parseResolution(std::string_view value) {
    const std::size_t x = value.find('x');
    if (x == std::string_view::npos) return std::nullopt;
    glm::ivec2 size{0, 0};
    if (!parsePositive(value.substr(0, x), size.x) || !parsePositive(value.substr(x + 1), size.y))
        return std::nullopt;
    if (size.x > obskur::render::kMaxTargetSize || size.y > obskur::render::kMaxTargetSize)
        return std::nullopt;
    return size;
}

// Splits engine options out of argv. Returns false on a malformed option.
bool parseArgs(int argc, char** argv, EntryOptions& options, std::vector<char*>& rest) {
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--playtest-replay") {
#if OBSKUR_EDITOR
            if (i + 1 >= argc || !options.replay.empty() || !*argv[i + 1]) return false;
            options.replay = argv[++i];
            continue;
#else
            obskur::log::error("--playtest-replay requires a development build");
            return false;
#endif
        }
        if (arg == "--hidden") {
            options.engine.hidden = true;
        } else if (arg == "--verify-clear") {
            options.engine.verifyClear = true;
        } else if (arg == "--capture-frames") {
            options.engine.captureFrames = true; // read frames back: logs the last frame's hash
        } else if (arg == "--mute") {
            options.engine.audio = false; // no audio device (CI smoke runs, tests)
        } else if (arg == "--overlay") {
            options.engine.showOverlay = true;
        } else if (arg == "--frames") {
            if (i + 1 >= argc || !parsePositive(argv[++i], options.maxFrames)) return false;
        } else if (arg == "--steps") {
            if (i + 1 >= argc || !parsePositive(argv[++i], options.steps)) return false;
        } else if (arg == "--scale-mode") {
            if (i + 1 >= argc) return false;
            options.engine.scaleMode = obskur::render::parseScaleMode(argv[++i]);
            if (!options.engine.scaleMode) return false;
        } else if (arg == "--camera-mode") {
            if (i + 1 >= argc) return false;
            options.engine.cameraMode = obskur::render::parseCameraMode(argv[++i]);
            if (!options.engine.cameraMode) return false;
        } else if (arg == "--pref-path") {
            if (i + 1 >= argc) return false;
            options.engine.prefPath = argv[++i];
        } else if (arg == "--quality") {
            if (i + 1 >= argc) return false;
            const auto quality = obskur::render::parseQuality(argv[++i]);
            if (!quality) return false;
            options.engine.quality = *quality;
        } else if (arg == "--resolution") {
            if (i + 1 >= argc) return false;
            options.resolution = parseResolution(argv[++i]);
            if (!options.resolution) return false;
        } else {
            rest.push_back(argv[i]);
        }
    }
    return !(options.maxFrames > 0 && options.steps > 0); // the two modes exclude each other
}

SDL_AppResult finish(const AppState& state) {
#if OBSKUR_EDITOR
    if (!state.options.replay.empty() && !state.engine->replayMatched()) {
        if (!state.engine->replayFailed()) obskur::log::error("Playtest incomplete");
        return SDL_APP_FAILURE;
    }
#else
    (void)state;
#endif
    return SDL_APP_SUCCESS;
}

void logStats(const obskur::Engine& engine) {
    obskur::log::info("rendered {} frames, ran {} fixed steps", engine.frameCount(),
                      engine.loop().stepCount());
    const obskur::RenderStats& r = engine.renderStats();
    if (r.sprites > 0) {
        obskur::log::info("last frame: {} sprites, {} culled, {} quads in {} draw calls", r.sprites,
                          r.culled, r.quads, r.drawCalls);
    }
    if (r.terrainChunks > 0) {
        obskur::log::info("terrain: {} chunks, {} quads drawn", r.terrainChunks, r.terrainQuads);
    }
    // Replay checks compare these between a recorded run and its replay (§18.2, M3.9).
    obskur::log::info("state hash {:016x} after {} steps", obskur::scene::stateHash(engine.scene()),
                      engine.scene().stepCount());
    if (const std::uint64_t h = engine.lastTargetHash(); h != 0) {
        obskur::log::info("frame hash {:016x}", h);
    }
    if (engine.overlayFrameCount() > 0) {
        obskur::log::info("debug overlay drew {} frames", engine.overlayFrameCount());
    }
}

} // namespace

SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
    auto state = std::make_unique<AppState>();

    std::vector<char*> rest;
    if (!parseArgs(argc, argv, state->options, rest)) {
        obskur::log::error(
            "usage: [--frames N | --steps N] [--hidden] [--mute] [--verify-clear] [--overlay] "
            "[--capture-frames] "
            "[--scale-mode integer-letterbox|integer-expand|fit] [--camera-mode pixel|smooth] "
            "[--quality full|soft|balanced|low] [--resolution WxH] [--pref-path DIR] [game "
            "options]");
        return SDL_APP_FAILURE;
    }
    obskur::AppDesc desc = obskurMain(std::span<char*>(rest));
    if (desc.startupFailed) return SDL_APP_FAILURE;
    if (state->options.resolution) desc.render.resolution = *state->options.resolution;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        obskur::log::error("SDL_Init failed: {}", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    state->engine = obskur::Engine::create(desc, state->options.engine);
    if (!state->engine) return SDL_APP_FAILURE;
    if (desc.start) desc.start(*state->engine);
    if (state->engine->startupFailed()) return SDL_APP_FAILURE;

#if OBSKUR_EDITOR
    if (!state->options.replay.empty() && !state->engine->replayCapture(state->options.replay)) {
        obskur::log::error("Invalid playtest recording: {}", state->options.replay);
        return SDL_APP_FAILURE;
    }
#endif
    *appstate = state.release();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto& state = *static_cast<AppState*>(appstate);
    if (event->type != SDL_EVENT_QUIT && state.engine->handleEvent(*event)) {
        return SDL_APP_CONTINUE; // the editor's (F1, or input ImGui is using)
    }
    switch (event->type) {
    case SDL_EVENT_QUIT:
        return finish(state);
    case SDL_EVENT_KEY_DOWN:
#if OBSKUR_EDITOR
        if (!event->key.repeat && event->key.key == SDLK_F8) state.engine->requestReport();
        if (!event->key.repeat && event->key.key == SDLK_F5) state.engine->saveSlot("quick");
        if (!event->key.repeat && event->key.key == SDLK_F9) state.engine->loadSlot("quick");
#endif
        if (!state.engine->hasFlow() && !state.engine->cutscene().active() &&
            event->key.key == SDLK_ESCAPE)
            return finish(state);
        break;
    default:
        break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto& state = *static_cast<AppState*>(appstate);
    obskur::Engine& engine = *state.engine;

    if (state.options.steps > 0) {
        if (!engine.step(state.options.steps)) return SDL_APP_FAILURE;
        logStats(engine);
        return finish(state);
    }

    if (!engine.tick()) return SDL_APP_FAILURE;
#if OBSKUR_EDITOR
    if (!state.options.replay.empty() && engine.replayFailed()) return SDL_APP_FAILURE;
#endif

    if (state.options.maxFrames > 0 &&
        engine.frameCount() >= static_cast<unsigned long long>(state.options.maxFrames)) {
        logStats(engine);
        return finish(state);
    }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult /*result*/) {
    // The engine (window and GL context) goes before SDL_Quit.
    delete static_cast<AppState*>(appstate);
}
