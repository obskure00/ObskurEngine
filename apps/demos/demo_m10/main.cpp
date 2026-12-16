// demo_m10 (roadmap M10.6): scripting, on the dusk river of demo_m8. The game starts at once:
// the intro cutscene (scripts/demo_m9/intro.lua) talks while the hero stands on the bank, and
// the chapel door (scripts/demo_m9/door.lua) greets the hero and lights its doorway when they
// step in. In a development build, edit either script while the demo runs: saving reloads it in
// place, keeping its state (the door counts visits), so a new greeting shows the next time the
// hero walks in. F1 opens the editor; its Console panel runs Lua lines against the scene.
//
//   demo_m10 [--assets DIR] [--autopilot]
//
// --autopilot waits for the intro's first line, walks the hero into the doorway, checks the
// door's greeting and glow, runs a console line, and logs "demo_m10: acceptance ok".

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;

constexpr const char* kMap = "maps/demo_m8/demo_m8.tmj";
constexpr const char* kPrefabs = "maps/demo_m8/prefabs";
constexpr const char* kPreset = "environments/dusk.json";
constexpr const char* kDoorScript = "scripts/demo_m9/door.lua";
constexpr const char* kIntroScript = "scripts/demo_m9/intro.lua";
constexpr glm::vec2 kDoorway{198.0f, 304.0f};
constexpr glm::vec2 kStart{13.0f * 16.0f, 19.8f * 16.0f};
constexpr const char* kIntroFirstLine = "Dusk by the river. The chapel is just up the bank.";
constexpr const char* kDoorGreeting = "The chapel door creaks open.";
constexpr const char* kConsoleLine = "Hello from the console.";
constexpr float kHour = 17.9f;
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;

glm::vec2 screenOf(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    return s / std::sqrt(s.x * s.x + s.y * s.y);
}

void quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const obskur::physics::Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

struct Demo {
    std::string assets = OBSKUR_DEMO_ASSETS;
    bool autopilot = false;
    entt::entity hero = entt::null;
    entt::entity door = entt::null;
    int stage = 0;
    int timer = 0;
    bool done = false;

    glm::vec3 ground(const obskur::scene::Scene& scene, glm::vec2 at) const {
        const glm::ivec2 cell{static_cast<int>(std::floor(at.x / 16.0f)),
                              static_cast<int>(std::floor(at.y / 16.0f))};
        const auto z = scene.map().contains(cell) ? obskur::world::surfaceZ(scene.map(), cell, at)
                                                  : std::nullopt;
        return {at, z.value_or(0.0f)};
    }

    bool build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = kPrefabs})) return false;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        for (const entt::entity e : reg.view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m10: the map has no hero");
            return false;
        }
        std::string error;
        if (!engine.loadEnvironment(kPreset, &error)) {
            obskur::log::error("demo_m10: {}", error);
            return false;
        }
        obskur::scene::Environment& env = scene.environment();
        env.dayMinutes = 0.0f;
        env.timeOfDay = kHour;
        env.fogDensity = 0.0f;
        obskur::scene::applyCycle(env);
        scene.teleport(hero, ground(scene, kStart));
        reg.emplace_or_replace<obskur::scene::Name>(hero, obskur::scene::Name{"hero"});
        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
#if OBSKUR_SCRIPTING
        // The chapel door, in Lua: a trigger in the doorway, a light inside it, and its script.
        door = scene.spawn(ground(scene, kDoorway));
        reg.emplace<obskur::scene::Name>(door, obskur::scene::Name{"chapel door"});
        reg.emplace<obskur::physics::Trigger>(
            door,
            obskur::physics::Trigger{.halfExtents = {8.0f, 8.0f}, .bottom = 0.0f, .top = 24.0f});
        reg.emplace<obskur::scene::Light>(
            door,
            obskur::scene::Light{.color = {255, 170, 90, 255}, .intensity = 0.2f, .radius = 36.0f});
        reg.emplace<obskur::script::Script>(door, obskur::script::Script{.path = kDoorScript});
        // The intro talks while the hero stands on the bank.
        if (auto* scripts = engine.scripts()) {
            if (const auto code = engine.assets().vfs().readText(kIntroScript)) {
                scripts->startChunk(*code, std::string("@") + kIntroScript);
            }
        }
        obskur::log::info("demo_m10: edit {} or {} while the demo runs; F1 opens the console",
                          kDoorScript, kIntroScript);
#else
        obskur::log::warn("demo_m10: this build has no scripting (OBSKUR_SCRIPTING=OFF)");
#endif
        scene.updateZones();
        return true;
    }

    void fail(std::string_view why) {
        obskur::log::error("demo_m10: acceptance failed: {}", why);
        done = true;
        quit();
    }

    void pilot(Engine& engine) {
        auto& devices = engine.inputDevices();
        auto& reg = engine.scene().registry();
        glm::vec2 dir{0.0f, 0.0f};
        ++timer;
        switch (stage) {
        case 0: // The intro's first line.
            if (engine.scriptLine() == kIntroFirstLine) {
                obskur::log::info("demo_m10: the intro script spoke");
                stage = 1;
                timer = 0;
            } else if (timer > 600) {
                fail("the intro never spoke");
            }
            break;
        case 1: { // Into the doorway.
            const Transform& t = reg.get<Transform>(hero);
            const glm::vec2 d = kDoorway - glm::vec2{t.x, t.y};
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            if (engine.scriptLine() == kDoorGreeting) {
                obskur::log::info("demo_m10: the door script greeted the hero");
                stage = 2;
                timer = 0;
            } else if (len > 2.0f) {
                dir = d / len;
            }
            if (timer > 900) fail("the door never greeted the hero");
            break;
        }
        case 2: // The doorway glows; the console runs a line.
            if (reg.get<obskur::scene::Light>(door).intensity <= 1.0f) {
                fail("the door script did not light the doorway");
                break;
            }
            if (!engine.runConsoleLine(std::string("say(\"") + kConsoleLine + "\", 1)")) {
                fail("the console line failed");
                break;
            }
            stage = 3;
            timer = 0;
            break;
        case 3:
            if (engine.scriptLine() == kConsoleLine) {
                obskur::log::info("demo_m10: acceptance ok (intro, door and console in Lua)");
                done = true;
                quit();
            } else if (timer > 120) {
                fail("the console's line never showed");
            }
            break;
        default:
            break;
        }
        const glm::vec2 stick = (dir.x == 0.0f && dir.y == 0.0f) ? dir : screenOf(dir);
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }

    void step(Engine& engine) {
        if (autopilot && !done) pilot(engine);
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--assets" && i + 1 < args.size()) demo->assets = args[++i];
    }
    return {
        .title = "ObskurEngine demo M10",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.06f, 0.055f, 0.1f, 1.0f},
        .assets = {.folders = {demo->assets}},
        .start =
            [demo](Engine& engine) {
                if (!demo->build(engine)) {
                    quit();
                    return;
                }
#if !OBSKUR_SCRIPTING
                if (demo->autopilot) {
                    obskur::log::info("demo_m10: acceptance skipped (no scripting)");
                    quit();
                    return;
                }
#endif
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
            },
    };
}
