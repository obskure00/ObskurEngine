// demo_m7 (roadmap M7.6): the M7 demo, colour and atmosphere through a day and night cycle. The
// demo_m5 map lit by the `dusk` environment preset (assets/environments/dusk.json): keyed sky,
// sun and moon light, height fog drifting in the low ground, cloud shadows, light shafts, a
// backdrop tree line with parallax, a glowing tree whose blossoms bloom into banded halos, and
// the banded vignette. The day starts at dusk and lasts four minutes.
//
//   demo_m7 [--assets DIR] [--autopilot --frames N] [--palette] [--hour H] [--shot FILE]
//
// In development builds F1 opens the overlay; its Environment panel tunes the preset live and
// "Save preset" writes its JSON to the log. --palette shows the frame in the devart palette.
// --hour H starts the day at hour H; --shot FILE (with --capture-frames) saves the 30th frame
// as a PNG at the art's resolution and quits.
//
// --autopilot runs a whole day in a few seconds while the hero walks east, then turns palette
// mode on and logs "demo_m7: acceptance ok" when the clock went round, the atmosphere and bloom
// passes ran, and (with --capture-frames) every pixel of the paletted frame is a palette colour
// (CI runs it with --frames).

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/anim/animator.hpp"
#include "sim/assets/image.hpp"
#include "sim/assets/palette.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::assets::Image;
using obskur::physics::Body;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;

constexpr const char* kMap = "maps/demo_m5/demo_m5.tmj";
constexpr const char* kPreset = "environments/dusk.json";
constexpr const char* kPalette = "devart/palette.hex";
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
constexpr float kTorchHeight = 14.0f;
constexpr float kLanternHeight = 18.0f;
constexpr float kDayMinutes = 4.0f;

void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

// A pool of light, 64 × 32, its alpha falling off in four steps.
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

// A small glowing tree, 24 × 32: a dark trunk and a crown of pale blossoms that glow.
Image glowTree(Image* emissive) {
    Image image(24, 32, {0, 0, 0, 0});
    *emissive = Image(24, 32, {0, 0, 0, 0});
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 24; ++x) {
            const float dx = float(x) + 0.5f - 12.0f;
            const float dy = float(y) + 0.5f - 11.0f;
            const bool crown = dx * dx / 110.0f + dy * dy / 90.0f < 1.0f;
            const bool trunk = y >= 16 && std::abs(dx) < 2.0f + float(y - 16) * 0.08f;
            if (crown) {
                // Blossoms in a hashed pattern: most of the crown glows, some leaves do not.
                const unsigned h = (unsigned(x) * 73856093u) ^ (unsigned(y) * 19349663u);
                const bool blossom = (h >> 3) % 5 != 0;
                image.set(x, y,
                          blossom ? glm::u8vec4{200, 215, 225, 255} : glm::u8vec4{70, 90, 95, 255});
                if (blossom) emissive->set(x, y, {90, 125, 160, 0});
            } else if (trunk) {
                image.set(x, y, {55, 45, 50, 255});
            }
        }
    }
    return image;
}

// The far tree line, 96 × 40: dark crowns along the top of the frame, open sky below them.
Image treeLine() {
    Image image(96, 40, {0, 0, 0, 0});
    for (int x = 0; x < 96; ++x) {
        const double fx = double(x);
        const int bottom =
            22 + static_cast<int>(6.0 * std::sin(fx * 0.21) + 4.0 * std::sin(fx * 0.57 + 1.3));
        for (int y = 0; y < std::clamp(bottom, 0, 40); ++y) {
            const bool edge = y >= bottom - 2;
            image.set(x, y, edge ? glm::u8vec4{24, 26, 34, 255} : glm::u8vec4{14, 15, 22, 255});
        }
    }
    return image;
}

struct Demo {
    bool autopilot = false;
    bool palette = false;
    float hour = -1.0f;
    entt::entity hero = entt::null;
    entt::entity lantern = entt::null;
    bool done = false;
    float lastHour = 0.0f;
    int wraps = 0;
    bool paletteOn = false;
    std::uint64_t paletteFrame = 0;
    std::string shot;
    std::string saved;

    void build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = "maps/demo_m4/prefabs"})) return;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        for (const entt::entity e : reg.view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m7: the map has no hero");
            return;
        }
        std::string error;
        if (!engine.loadEnvironment(kPreset, &error)) {
            obskur::log::error("demo_m7: {}", error);
            return;
        }
        obskur::scene::Environment& env = scene.environment();
        env.dayMinutes = autopilot ? 0.05f : kDayMinutes; // the autopilot's day lasts 3 s
        if (hour >= 0.0f) env.timeOfDay = hour;
        lastHour = env.timeOfDay;
        if (palette && !engine.loadPalette(kPalette, Engine::kDefaultPaletteDither, &error)) {
            obskur::log::error("demo_m7: {}", error);
        }

        const Transform start = reg.get<Transform>(hero);
        // Pools of light under the map's torches.
        const std::uint32_t pool = engine.addSpriteImage("demo_m7/pool", lightPool());
        std::vector<glm::vec3> torches;
        for (auto [e, light, t] : reg.view<const obskur::scene::Light, const Transform>().each()) {
            torches.push_back({t.x, t.y, t.z});
        }
        for (const glm::vec3 torch : torches) {
            const entt::entity p = scene.spawn(torch - glm::vec3(0.0f, 0.0f, kTorchHeight));
            reg.emplace<obskur::scene::LightSprite>(
                p, obskur::scene::LightSprite{.image = pool,
                                              .pivot = {32, 16},
                                              .color = {255, 170, 90, 255},
                                              .intensity = 0.35f,
                                              .below = 3.0f,
                                              .above = 3.0f});
        }
        // The glowing tree: its blossoms bloom (emissive strength 1.5) and pool pale light.
        Image glow;
        const Image tree = glowTree(&glow);
        const glm::vec3 treeFoot{start.x + 40.0f, start.y - 24.0f, start.z};
        const entt::entity t = scene.spawn(treeFoot);
        reg.emplace<obskur::scene::Sprite>(
            t,
            obskur::scene::Sprite{.image = engine.addSpriteImage("demo_m7/glow_tree", tree, &glow),
                                  .pivot = {12, 31},
                                  .emissiveStrength = 1.5f});
        reg.emplace<obskur::scene::LightSprite>(
            t, obskur::scene::LightSprite{.image = pool,
                                          .pivot = {32, 16},
                                          .color = {170, 210, 255, 255},
                                          .intensity = 0.5f});
        reg.emplace<obskur::scene::Light>(scene.spawn(treeFoot + glm::vec3(0.0f, 0.0f, 20.0f)),
                                          obskur::scene::Light{.color = {180, 215, 255, 255},
                                                               .intensity = 0.6f,
                                                               .radius = 48.0f});
        // Light shafts through the canopy, fading with the sun.
        const glm::vec3 shafts[] = {
            {-30.0f, -40.0f, 0.0f}, {10.0f, -56.0f, 0.0f}, {60.0f, 20.0f, 0.0f}};
        for (const glm::vec3 offset : shafts) {
            const entt::entity s = scene.spawn(glm::vec3(start.x, start.y, start.z) + offset);
            reg.emplace<obskur::scene::LightShaft>(
                s, obskur::scene::LightShaft{.intensity = 0.3f, .width = 12.0f, .length = 80.0f});
        }
        // The tree line behind everything, drifting slower than the world.
        const entt::entity line = reg.create();
        reg.emplace<obskur::scene::Backdrop>(
            line,
            obskur::scene::Backdrop{.image = engine.addSpriteImage("demo_m7/tree_line", treeLine()),
                                    .parallax = {0.3f, 0.1f}});
        // The hero's lantern.
        lantern = scene.spawn({start.x, start.y, start.z + kLanternHeight});
        reg.emplace<obskur::scene::Light>(
            lantern, obskur::scene::Light{
                         .color = {200, 220, 255, 255}, .intensity = 1.0f, .radius = 56.0f});

        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        obskur::log::info("demo_m7: the dusk preset, {} torches, a glowing tree, {} shafts, a "
                          "day of {} min{}",
                          torches.size(), std::size(shafts), env.dayMinutes,
                          autopilot ? ", autopilot on" : "");
    }

    void step(Engine& engine) {
        if (hero == entt::null || !engine.scene().registry().valid(hero)) return;
        auto& reg = engine.scene().registry();
        const Transform& t = reg.get<Transform>(hero);
        Transform& l = reg.get<Transform>(lantern);
        l.x = t.x;
        l.y = t.y;
        l.z = t.z + kLanternHeight;
        const obskur::scene::Environment& env = engine.scene().environment();
        if (env.timeOfDay < lastHour) ++wraps;
        lastHour = env.timeOfDay;
        engine.setOverlayNote(
            std::format("{:02}:{:02}, hero ({:.0f}, {:.0f}, {:.0f})", int(env.timeOfDay),
                        int(std::fmod(env.timeOfDay, 1.0f) * 60.0f), t.x, t.y, t.z));
        if (engine.savedEnvironment() != saved) {
            saved = engine.savedEnvironment();
            obskur::log::info("demo_m7: saved preset:\n{}", saved);
        }
        if (!shot.empty() && engine.frameCount() >= 30 && engine.lastTarget().width > 0) {
            obskur::log::info("demo_m7: {} {}",
                              obskur::assets::savePng(engine.lastTarget(), shot) ? "saved"
                                                                                 : "could not save",
                              shot);
            shot.clear();
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        }
        if (!autopilot || done) return;
        glm::vec2 stick = glm::normalize(glm::vec2{1.0f, 0.5f}) * 0.5f;
        const std::uint64_t frame = engine.frameCount();
        if (wraps > 0 && !paletteOn) {
            std::string error;
            paletteOn = engine.loadPalette(kPalette, Engine::kDefaultPaletteDither, &error);
            if (!paletteOn) obskur::log::error("demo_m7: {}", error);
            paletteFrame = frame;
        }
        if (paletteOn && frame >= paletteFrame + 3) {
            accept(engine);
            done = true;
            stick = {0.0f, 0.0f};
        }
        engine.inputDevices().gamepadAxis(kPadLeftX, stick.x);
        engine.inputDevices().gamepadAxis(kPadLeftY, stick.y);
    }

    void accept(Engine& engine) {
        const double atmosphere = engine.passMilliseconds("atmosphere");
        const double bloom = engine.passMilliseconds("bloom");
        bool closed = true;
        const Image& frame = engine.lastTarget();
        const obskur::assets::Palette* pal = engine.palette();
        if (frame.width > 0 && pal != nullptr) {
            for (int y = 0; y < frame.height; ++y) {
                for (int x = 0; x < frame.width; ++x)
                    closed = closed && pal->contains(frame.at(x, y));
            }
        }
        obskur::log::info("demo_m7: the day went round {} time(s); atmosphere {:.3f} ms, bloom "
                          "{:.3f} ms; palette closure {}",
                          wraps, atmosphere, bloom,
                          frame.width > 0 ? (closed ? "holds" : "broken") : "not checked");
        if (wraps > 0 && atmosphere >= 0.0 && bloom >= 0.0 && closed &&
            obskur::gfx::debugCounters().errors == 0) {
            obskur::log::info("demo_m7: acceptance ok (a day and night cycle with the dusk "
                              "preset, fog, clouds, shafts, backdrop, bloom and palette mode)");
        } else {
            obskur::log::error("demo_m7: acceptance failed");
        }
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    std::string assets = OBSKUR_DEMO_ASSETS;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--palette") demo->palette = true;
        if (a == "--shot" && i + 1 < args.size()) demo->shot = args[++i];
        if (a == "--assets" && i + 1 < args.size()) assets = args[++i];
        if (a == "--hour" && i + 1 < args.size()) {
            // std::from_chars for float is missing from Apple's libc++: go through strtof.
            const char* h = args[++i];
            char* end = nullptr;
            const float v = std::strtof(h, &end);
            if (end != h && *end == '\0' && std::isfinite(v)) demo->hour = v;
        }
    }
    return {
        .title = "ObskurEngine demo M7",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.06f, 0.055f, 0.1f, 1.0f},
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
