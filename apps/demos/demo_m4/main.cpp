// demo_m4 (roadmap M4.7): the M4 demo. A Tiled map painted with the devart terrain sheet
// (assets/maps/demo_m4/demo_m4.tmj): a plateau with a stone block and a ramp, a pond, animated
// torches, a fence and a hero spawned from its prefab, whose Animator plays the Aseprite sheet's
// walk clip in the direction it faces and idles when it stops.
//
//   demo_m4 [--assets DIR] [--autopilot] [--frames N | --steps N]
//
// The assets folder (default: the source tree's assets/) is mounted as is, so in development
// builds saving the map in Tiled, or any of its images, updates the running demo without a
// restart (§13.3): the tiles are re-packed and the hero keeps its place. Files under
// assets/shaders/ override the built-in quad shaders the same way.
//
// --autopilot walks the hero east and then lets it rest, checking the clips, and logs
// "demo_m4: acceptance ok" (CI runs it).

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tiled_map.hpp"

#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::physics::Body;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;

constexpr const char* kMap = "maps/demo_m4/demo_m4.tmj";
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;

// Walk while moving on the ground, idle otherwise, in the direction the controls face.
void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

// The clip an animator plays, by name ("walk_e"), or "" while unresolved.
std::string clipName(Engine& engine, const Animator& a) {
    const auto& sheet = engine.assets().get<obskur::anim::SpriteSheet>(a.sheet);
    if (a.clipIndex < 0 || std::size_t(a.clipIndex) >= sheet.clips.size()) return {};
    return sheet.clips[static_cast<std::size_t>(a.clipIndex)].name;
}

struct Demo {
    bool autopilot = false;
    entt::entity hero = entt::null;
    int steps = 0;
    bool walked = false;
    bool done = false;

    void build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = "maps/demo_m4/prefabs"})) return;
        auto& scene = engine.scene();
        for (const entt::entity e : scene.registry().view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m4: the map has no hero");
            return;
        }
        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        const obskur::world::TiledMap* map = engine.tiledMap();
        obskur::log::info("demo_m4: {}×{} map, {} tiles, {} entities, {} walls{}", map->size.x,
                          map->size.y, map->tiles.size(), engine.mapInstance().entities.size(),
                          engine.mapInstance().walls, autopilot ? ", autopilot on" : "");
    }

    // The autopilot: walk east for a second, then rest for half a second.
    void step(Engine& engine) {
        if (hero == entt::null || !engine.scene().registry().valid(hero)) return;
        auto& reg = engine.scene().registry();
        const Transform& t = reg.get<Transform>(hero);
        const Animator& a = reg.get<Animator>(hero);
        engine.setOverlayNote(std::format("Hero ({:.1f}, {:.1f}, {:.1f}) clip {}", t.x, t.y, t.z,
                                          clipName(engine, a)));
        if (!autopilot || done) return;
        ++steps;
        glm::vec2 stick{0.0f, 0.0f};
        if (steps <= 60) {
            stick = glm::normalize(glm::vec2{1.0f, 0.5f}); // world east on screen
            if (steps == 60) {
                walked = clipName(engine, a) == "walk_e";
                obskur::log::info("demo_m4: walking, clip {} at ({:.1f}, {:.1f})",
                                  clipName(engine, a), t.x, t.y);
            }
        } else if (steps == 90) {
            const bool idle = clipName(engine, a) == "idle";
            obskur::log::info("demo_m4: resting, clip {}", clipName(engine, a));
            if (walked && idle) {
                obskur::log::info("demo_m4: acceptance ok (walk and idle clips on the Tiled "
                                  "map's hero)");
            } else {
                obskur::log::error("demo_m4: acceptance failed");
            }
            done = true;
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
        if (a == "--assets" && i + 1 < args.size()) assets = args[++i];
    }
    return {
        .title = "ObskurEngine demo M4",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f}, // dusk violet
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
