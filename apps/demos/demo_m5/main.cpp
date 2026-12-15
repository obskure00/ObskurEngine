// demo_m5 (roadmap M5.8): the M5 demo, a lit night scene. The demo_m4 map
// (assets/maps/demo_m5/demo_m5.tmj reuses its tilesets) at night with banded light: each torch
// tile has a flickering point light from the map's `Lights` layer, a hand-drawn pool of light on
// the ground under it (a light sprite) and smoke rising from it (translucent sprites), and the
// hero carries a lantern.
//
//   demo_m5 [--assets DIR] [--autopilot --frames N] [--bench]
//
// In development builds F1 opens the overlay, whose Render panel shows the buffers (albedo,
// normals, nearness, height, light, emissive), switches passes and times them on the GPU.
//
// --autopilot walks the hero east, shows every buffer view for a frame, checks after 40 frames
// that lights, light pools and smoke were drawn and that every pass has a GPU time, and logs
// "demo_m5: acceptance ok" (CI runs it with --frames).
//
// --bench measures the shadow cost (roadmap M6.4, ARCHITECTURE.md §19) on the machine it runs
// on: the same scene in the afternoon sun, with the torches and the lantern casting shadows. The
// hero stands still while it renders three phases of kBenchFrames frames each: no ray-marched
// shadows, sun shadows, then sun and light shadows. It logs each phase's average GPU time per
// pass and in all, then the cost of the shadows, and quits. Add --resolution 640x360 for the
// budget's resolution.

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/gbuffer.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <SDL3/SDL_events.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::assets::Image;
using obskur::physics::Body;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;

constexpr const char* kMap = "maps/demo_m5/demo_m5.tmj";
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
constexpr float kTorchHeight = 14.0f; // the map's lights hang this far above the ground
constexpr float kLanternHeight = 18.0f;

void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

// A warm pool of light: an ellipse 64 × 32 whose alpha falls off in four steps.
Image lightPool() {
    Image image(64, 32, {0, 0, 0, 0});
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const float dx = (float(x) + 0.5f - 32.0f) / 32.0f;
            const float dy = (float(y) + 0.5f - 16.0f) / 16.0f;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= 1.0f) continue;
            const int step = std::min(1 + static_cast<int>((1.0f - d) * 4.0f), 4);
            image.set(x, y, {255, 255, 255, static_cast<std::uint8_t>(step * 50)});
        }
    }
    return image;
}

// A puff of smoke: three soft lobes, alpha in steps of 30.
Image smokePuff() {
    Image image(16, 16, {0, 0, 0, 0});
    const float lobes[3][3] = {{5.5f, 9.5f, 5.0f}, {10.5f, 9.0f, 5.0f}, {8.0f, 5.5f, 4.5f}};
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            float a = 0.0f;
            for (const auto& l : lobes) {
                const float d = std::hypot(float(x) + 0.5f - l[0], float(y) + 0.5f - l[1]);
                a = std::max(a, 1.0f - d / l[2]);
            }
            const int step = std::clamp(static_cast<int>(a * 6.0f), 0, 4);
            if (step > 0) image.set(x, y, {170, 165, 175, static_cast<std::uint8_t>(step * 30)});
        }
    }
    return image;
}

// Smoke rising from a torch: drifts up and east, fading, then starts again.
struct Smoke {
    glm::vec3 origin{0.0f};
    int age = 0;
};
constexpr int kSmokeLife = 150; // steps

void smokeSystem(obskur::scene::SystemContext& ctx) {
    for (auto [e, smoke, t, sprite] :
         ctx.registry.view<Smoke, Transform, obskur::scene::Sprite>().each()) {
        smoke.age = (smoke.age + 1) % kSmokeLife;
        const float f = float(smoke.age) / float(kSmokeLife);
        t.x = smoke.origin.x + 6.0f * f;
        t.y = smoke.origin.y - 2.0f * f;
        t.z = smoke.origin.z + 26.0f * f;
        sprite.tint.a = static_cast<std::uint8_t>(255.0f * (1.0f - f) * std::min(f * 6.0f, 1.0f));
    }
}

constexpr int kBenchWarmup = 30;  // frames dropped at the start of each phase
constexpr int kBenchFrames = 240; // frames per phase, the warm-up included
constexpr const char* kBenchPhases[] = {"no shadows", "sun shadows", "sun and light shadows"};

// Average GPU milliseconds per pass over a phase.
struct BenchPhase {
    std::vector<double> sum;
    int frames = 0;
};

struct Demo {
    bool autopilot = false;
    bool bench = false;
    std::uint64_t lastFrame = 0;
    std::uint64_t benchStart = 0;
    int phase = -1;
    std::vector<BenchPhase> phases;
    std::vector<std::string> passNames;
    entt::entity hero = entt::null;
    entt::entity lantern = entt::null;
    int viewsShown = 0;
    bool done = false;
    std::size_t maxLights = 0;
    std::size_t maxLightSprites = 0;
    std::size_t maxTranslucent = 0;

    std::uint32_t addImage(Engine& engine, const Image& image) {
        const auto region = engine.atlas().add(image);
        if (!region) return 0;
        engine.spriteImages().push_back(*region);
        return static_cast<std::uint32_t>(engine.spriteImages().size() - 1);
    }

    void build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = "maps/demo_m4/prefabs"})) return;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        for (const entt::entity e : reg.view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m5: the map has no hero");
            return;
        }
        // Night, with the light in six bands; the benchmark runs in the afternoon sun.
        obskur::scene::Environment& env = scene.environment();
        env.lit = true;
        env.timeOfDay = bench ? 15.0f : 23.0f;
        env.ambient = 0.18f;
        env.lightBands = 6;

        // Under each torch light a pool of light, above it smoke.
        const std::uint32_t pool = addImage(engine, lightPool());
        const std::uint32_t puff = addImage(engine, smokePuff());
        std::vector<glm::vec3> torches;
        for (auto [e, light, t] : reg.view<const obskur::scene::Light, const Transform>().each()) {
            torches.push_back({t.x, t.y, t.z});
        }
        for (const glm::vec3 torch : torches) {
            const glm::vec3 ground = torch - glm::vec3(0.0f, 0.0f, kTorchHeight);
            const entt::entity p = scene.spawn(ground);
            reg.emplace<obskur::scene::LightSprite>(
                p, obskur::scene::LightSprite{.image = pool,
                                              .pivot = {32, 16},
                                              .color = {255, 170, 90, 255},
                                              .intensity = 0.35f,
                                              .below = 3.0f,
                                              .above = 3.0f});
            for (int i = 0; i < 2; ++i) {
                const glm::vec3 from = torch + glm::vec3(0.0f, 0.0f, 4.0f);
                const entt::entity s = scene.spawn(from);
                reg.emplace<obskur::scene::Sprite>(
                    s, obskur::scene::Sprite{.image = puff, .pivot = {8, 15}, .translucent = true});
                reg.emplace<Smoke>(s, Smoke{.origin = from, .age = i * kSmokeLife / 2});
            }
        }
        // The hero's lantern: a light that follows it.
        const Transform& h = reg.get<Transform>(hero);
        lantern = scene.spawn({h.x, h.y, h.z + kLanternHeight});
        reg.emplace<obskur::scene::Light>(
            lantern, obskur::scene::Light{
                         .color = {200, 220, 255, 255}, .intensity = 1.2f, .radius = 56.0f});

        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.systems().add(obskur::scene::Phase::Gameplay, "smoke", smokeSystem);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        obskur::log::info("demo_m5: {} torches with light pools and smoke, a lantern{}",
                          torches.size(),
                          bench ? ", benchmark on" : (autopilot ? ", autopilot on" : ""));
    }

    // Shadows for a benchmark phase: 0 none, 1 the sun, 2 the sun and every light.
    void setShadows(Engine& engine, int level) {
        auto& scene = engine.scene();
        scene.environment().terrainShadows = level >= 1;
        for (auto [e, light] : scene.registry().view<obskur::scene::Light>().each()) {
            light.shadows = level >= 2;
        }
    }

    void benchStep(Engine& engine) {
        const std::uint64_t frame = engine.frameCount();
        if (frame == lastFrame) return; // one sample per rendered frame
        lastFrame = frame;
        if (phase < 0) {
            for (const auto& pass : engine.pipeline().passes()) passNames.push_back(pass->name());
            phases.assign(std::size(kBenchPhases), {std::vector<double>(passNames.size()), 0});
            phase = 0;
            benchStart = frame;
            setShadows(engine, 0);
            return;
        }
        const auto inPhase = static_cast<int>(frame - benchStart);
        if (inPhase >= kBenchWarmup) {
            BenchPhase& p = phases[std::size_t(phase)];
            for (std::size_t i = 0; i < passNames.size(); ++i) {
                p.sum[i] += std::max(engine.passMilliseconds(passNames[i]), 0.0);
            }
            ++p.frames;
        }
        if (inPhase + 1 < kBenchFrames) return;
        if (++phase < static_cast<int>(std::size(kBenchPhases))) {
            benchStart = frame + 1;
            setShadows(engine, phase);
            return;
        }
        report(engine);
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    }

    void report(Engine& engine) {
        const glm::ivec2 size = engine.cameraView().framebufferSize;
        obskur::log::info("demo_m5 bench: GPU ms per pass at {}x{}, average of {} frames each",
                          size.x, size.y, kBenchFrames - kBenchWarmup);
        std::vector<double> totals;
        for (std::size_t k = 0; k < phases.size(); ++k) {
            const BenchPhase& p = phases[k];
            double total = 0.0;
            std::string row;
            for (std::size_t i = 0; i < passNames.size(); ++i) {
                const double ms = p.sum[i] / std::max(p.frames, 1);
                total += ms;
                row += std::format(" {} {:.3f},", passNames[i], ms);
            }
            totals.push_back(total);
            obskur::log::info("demo_m5 bench: {}: total {:.3f} ms;{}", kBenchPhases[k], total, row);
        }
        obskur::log::info("demo_m5 bench: sun shadows cost {:.3f} ms, light shadows {:.3f} ms "
                          "more; the budget for all passes is 4 ms at 640x360",
                          totals[1] - totals[0], totals[2] - totals[1]);
    }

    void step(Engine& engine) {
        if (hero == entt::null || !engine.scene().registry().valid(hero)) return;
        auto& reg = engine.scene().registry();
        const Transform& t = reg.get<Transform>(hero);
        Transform& l = reg.get<Transform>(lantern);
        l.x = t.x;
        l.y = t.y;
        l.z = t.z + kLanternHeight;
        const obskur::RenderStats& r = engine.renderStats();
        engine.setOverlayNote(std::format("Hero ({:.1f}, {:.1f}, {:.1f}), view {}", t.x, t.y, t.z,
                                          obskur::render::debugViewName(engine.debugView())));
        if (bench) {
            benchStep(engine);
            return;
        }
        if (!autopilot || done) return;
        // The autopilot counts rendered frames, since the buffer views and pass timings are
        // per frame: run it with --frames.
        const std::uint64_t frame = engine.frameCount();
        maxLights = std::max(maxLights, r.lights);
        maxLightSprites = std::max(maxLightSprites, r.lightSprites);
        maxTranslucent = std::max(maxTranslucent, r.translucentQuads);
        glm::vec2 stick = glm::normalize(glm::vec2{1.0f, 0.5f}); // walk east all along
        if (frame >= 20 && frame < 20 + std::uint64_t(obskur::render::kDebugViewCount)) {
            // One frame in each buffer view, then back to the final frame.
            const auto view = static_cast<int>(frame - 19) % obskur::render::kDebugViewCount;
            engine.setDebugView(static_cast<obskur::render::DebugView>(view));
            ++viewsShown;
        } else if (frame >= 20 + std::uint64_t(obskur::render::kDebugViewCount)) {
            engine.setDebugView(obskur::render::DebugView::Final);
        }
        if (frame >= 40) {
            bool timed = true;
            for (const auto& pass : engine.pipeline().passes()) {
                timed = timed && engine.passMilliseconds(pass->name()) >= 0.0;
            }
            obskur::log::info("demo_m5: lights {}, light sprites {}, smoke quads {}, views {}, "
                              "gbuffer {:.3f} ms, lighting {:.3f} ms",
                              maxLights, maxLightSprites, maxTranslucent, viewsShown,
                              engine.passMilliseconds("gbuffer"),
                              engine.passMilliseconds("lighting"));
            if (maxLights >= 3 && maxLightSprites >= 1 && maxTranslucent >= 1 && timed &&
                viewsShown > 0 && obskur::gfx::debugCounters().errors == 0) {
                obskur::log::info("demo_m5: acceptance ok (lit night scene with torches, light "
                                  "pools, smoke and the render debug views)");
            } else {
                obskur::log::error("demo_m5: acceptance failed (timed {})", timed);
            }
            done = true;
            stick = {0.0f, 0.0f};
        }
        engine.inputDevices().gamepadAxis(kPadLeftX, stick.x);
        engine.inputDevices().gamepadAxis(kPadLeftY, stick.y);
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    std::string assets = OBSKUR_DEMO_ASSETS;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--bench") demo->bench = true;
        if (a == "--assets" && i + 1 < args.size()) assets = args[++i];
    }
    return {
        .title = "ObskurEngine demo M5",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.05f, 0.045f, 0.09f, 1.0f}, // night
        .render = {},
        .assets = {.folders = {assets}},
        .start =
            [demo](Engine& engine) {
                demo->build(engine);
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                demo->step(engine);
            },
    };
}
