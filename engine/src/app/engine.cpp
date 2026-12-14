#include "app/engine.hpp"

#include "core/log.hpp"
#include "gfx/device.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace obskur {
namespace {

std::uint8_t toUnorm8(float v) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

bool verifyClear(const platform::Window& window, const glm::vec4& c) {
    const glm::ivec2 size = window.pixelSize();
    const glm::u8vec4 got = gfx::readPixel(size.x / 2, size.y / 2);
    const glm::u8vec4 want{toUnorm8(c.r), toUnorm8(c.g), toUnorm8(c.b), toUnorm8(c.a)};
    for (int i = 0; i < 3; ++i) { // alpha of the default framebuffer is not guaranteed to be kept
        if (std::abs(int(got[i]) - int(want[i])) > 1) {
            log::error("clear check failed: got {} {} {} {}, want {} {} {} {}", got.r, got.g, got.b,
                       got.a, want.r, want.g, want.b, want.a);
            return false;
        }
    }
    log::info("clear check passed: {} {} {}", got.r, got.g, got.b);
    return true;
}

} // namespace

std::unique_ptr<Engine> Engine::create(const AppDesc& desc, const EngineOptions& options) {
    auto window = platform::Window::create({
        .title = desc.title,
        .width = desc.window.width,
        .height = desc.window.height,
        .hidden = options.hidden,
        .vsync = true,
    });
    if (!window || !gfx::init(platform::Window::glLoader())) return nullptr;
    return std::unique_ptr<Engine>(new Engine(desc, options, std::move(window)));
}

Engine::Engine(const AppDesc& desc, const EngineOptions& options,
               std::unique_ptr<platform::Window> window)
    : desc_(desc), options_(options), window_(std::move(window)), loop_(clock_) {}

Engine::~Engine() = default;

bool Engine::tick() {
    const TickResult r = loop_.tick([this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(r.alpha);
}

bool Engine::step(int n) {
    loop_.step(n, [this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(1.0);
}

void Engine::fixedUpdate(double dt) {
    // The scheduler phases (§7.3), input latching and event dispatch run here from M3 on.
    if (fixedUpdateHook_) fixedUpdateHook_(dt);
}

bool Engine::renderAndPresent(double /*alpha*/) {
    // Extraction will interpolate between the previous and current step with alpha (§9.2).
    const glm::ivec2 size = window_->pixelSize();
    gfx::setViewport(size);
    gfx::clear(desc_.clearColor);
    for (const DebugRect& r : debugRects_) {
        // Top-left, y-down rectangle to GL's bottom-left origin.
        gfx::fillRect({r.pos.x, size.y - r.pos.y - r.size.y}, r.size, r.color);
    }

    if (options_.captureFrames) {
        lastFrame_ = gfx::readImage(size);
        for (std::size_t i = 3; i < lastFrame_.pixels.size(); i += 4) lastFrame_.pixels[i] = 255;
    }

    if (options_.verifyClear && frames_ == 0 && !verifyClear(*window_, desc_.clearColor)) {
        return false;
    }

    window_->swap();
    ++frames_;
    return true;
}

} // namespace obskur
