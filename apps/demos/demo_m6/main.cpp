// demo_m6 (roadmap M6.4): shadows and grounding, on the multi-level terrain of demo_m2 and
// demo_m3 in a lit environment whose day runs fast (a whole day in under a minute). The hero
// has a blob shadow (it shrinks and fades as the hero jumps or falls, and always lies on the
// ground below) and a silhouette shadow sheared along the sun. Standing stones are occluders,
// so with the plateau, the stone block and the pillars they cast ray-marched sun shadows that
// swing from west to east through the day; after dusk a lamp by the path casts light shadows.
//
//   demo_m6 [--autopilot] [--hour H]
//
// Move with WASD or the left stick, jump with Space or South. T switches the ray-marched sun
// shadows off and on; the overlay note shows the hour. demo_m5 --bench measures the shadows'
// GPU cost (M6.4).
//
// --autopilot walks the hero south off the plateau (checking that its blob shadow lies on the
// ground below while it falls), then east past the stones while the sun crosses the sky, checks
// that the shadow pass ran with a GPU time, and logs "demo_m6: acceptance ok".

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"

#include "../common/demo_terrain.hpp"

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
using obskur::assets::Image;
using obskur::physics::Body;
using obskur::scene::PlayerControl;
using obskur::scene::Sprite;
using obskur::scene::Transform;
namespace devart = obskur::devart;

constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
// The hero starts on the plateau (level 1), just north of its south cliff (y = 288).
constexpr glm::vec3 kStart{360.0f, 270.0f, 16.0f};
constexpr float kDayMinutes = 0.8f; // a whole day in 48 seconds
constexpr float kStartHour = 7.0f;

glm::vec2 screenOf(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    return s / std::sqrt(s.x * s.x + s.y * s.y);
}

void quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

Image crop(const Image& sheet, glm::ivec2 pos, glm::ivec2 size) {
    Image out(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) out.set(x, y, sheet.at(pos.x + x, pos.y + y));
    }
    return out;
}

// A standing stone: a rounded grey slab, lit from the upper left.
Image standingStone() {
    constexpr int w = 8;
    constexpr int h = 26;
    Image out(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (y < 2 && (x == 0 || x == w - 1)) continue; // rounded top
            const bool edge = x == 0 || x == w - 1 || y == 0;
            const auto shade = static_cast<std::uint8_t>(edge ? 70 : (x < w / 2 ? 150 : 118));
            out.set(x, y,
                    {shade, static_cast<std::uint8_t>(shade + 4),
                     static_cast<std::uint8_t>(shade + 10), 255});
        }
    }
    return out;
}

// A lamp post: a dark post with a warm lamp on top.
Image lampPost() {
    constexpr int w = 5;
    constexpr int h = 22;
    Image out(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (y < 4) {
                out.set(x, y, {250, 200, 110, 255});
            } else if (x == 2) {
                out.set(x, y, {48, 40, 44, 255});
            }
        }
    }
    return out;
}

struct Demo {
    bool autopilot = false;
    float hour = kStartHour;
    entt::entity hero = entt::null;
    std::uint32_t frames[4][4]{};
    // Autopilot state.
    int stage = 0;
    int timer = 0;
    bool fellWithShadowBelow = false;
    float startHour = 0.0f;
    bool done = false;

    bool build(Engine& engine) {
        const std::optional<demo::Art> art = demo::loadArt(engine);
        if (!art) return false;
        engine.setTerrain(demo::buildMap(), demo::style(), art->tiles);
        const devart::Output sheets = devart::generate(devart::kDefaultSeed);
        for (int dir = 0; dir < 4; ++dir) {
            for (int frame = 0; frame < 4; ++frame) {
                frames[dir][frame] = engine.addSpriteImage(
                    std::format("demo_m6/hero_{}_{}", dir, frame),
                    crop(sheets.character,
                         {frame * devart::kCharacterFrame.x, dir * devart::kCharacterFrame.y},
                         devart::kCharacterFrame));
            }
        }
        const std::uint32_t stone = engine.addSpriteImage("demo_m6/stone", standingStone());
        const std::uint32_t lamp = engine.addSpriteImage("demo_m6/lamp", lampPost());

        obskur::scene::Scene& scene = engine.scene();
        auto& reg = scene.registry();
        obskur::scene::Environment& env = scene.environment();
        env.lit = true;
        env.timeOfDay = hour;
        env.dayMinutes = kDayMinutes;
        env.ambient = 0.35f;
        env.terrainShadows = true;
        obskur::scene::applyCycle(env);

        hero = scene.spawn(kStart);
        Body body;
        body.radius = 4.0f;
        body.height = 24.0f;
        reg.emplace<Body>(hero, body);
        reg.emplace<PlayerControl>(hero);
        reg.emplace<Sprite>(
            hero, Sprite{.image = frames[0][0],
                         .pivot = {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1}});
        reg.emplace<obskur::scene::BlobShadow>(hero);
        reg.emplace<obskur::scene::SilhouetteShadow>(hero);

        // Standing stones along the path south of the plateau.
        for (int i = 0; i < 5; ++i) {
            const glm::vec3 at{300.0f + 40.0f * static_cast<float>(i),
                               330.0f - 6.0f * static_cast<float>(i % 2), 0.0f};
            const entt::entity s = scene.spawn(at);
            reg.emplace<Sprite>(s, Sprite{.image = stone, .pivot = {4, 25}});
            obskur::scene::Occluder occluder;
            occluder.radius = 3.0f;
            occluder.top = 26.0f;
            reg.emplace<obskur::scene::Occluder>(s, occluder);
            reg.emplace<obskur::scene::SilhouetteShadow>(s);
            reg.emplace<obskur::scene::BlobShadow>(
                s, obskur::scene::BlobShadow{.radius = 5.0f, .strength = 0.4f});
        }
        // The lamp, between two stones: its light casts shadows from them at night.
        const entt::entity post = scene.spawn({340.0f, 352.0f, 0.0f});
        reg.emplace<Sprite>(post, Sprite{.image = lamp, .pivot = {2, 21}});
        const entt::entity light = scene.spawn({340.0f, 352.0f, 20.0f});
        obskur::scene::Light l;
        l.color = {255, 190, 120, 255};
        l.intensity = 1.4f;
        l.radius = 72.0f;
        l.shadows = true;
        reg.emplace<obskur::scene::Light>(light, l);

        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Animation, "hero animation",
                            [this](obskur::scene::SystemContext& ctx) { animate(ctx); });
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        auto bindings = engine.bindings();
        if (const auto extra = obskur::input::Bindings::fromJson(
                R"({ "actions": { "sun_shadows": ["key:T"] }, "axes": {} })")) {
            for (const auto& a : extra->actions) bindings.actions.push_back(a);
        }
        engine.setBindings(bindings);
        startHour = hour;
        obskur::log::info("demo_m6: day from {:.1f} h, a day every {} minutes{}", hour, kDayMinutes,
                          autopilot ? ", autopilot on" : "");
        return true;
    }

    void animate(obskur::scene::SystemContext& ctx) {
        constexpr std::uint64_t kStepsPerFrame = devart::kCharacterFrameMs * 60 / 1000;
        for (auto [e, control, body, sprite] :
             ctx.registry.view<const PlayerControl, const Body, Sprite>().each()) {
            const int row = static_cast<int>(control.facing);
            const bool walking = control.moving && body.onGround;
            const int frame = walking ? static_cast<int>((ctx.step / kStepsPerFrame) % 4) : 0;
            sprite.image = frames[row][frame];
        }
    }

    void fail(std::string_view why) {
        obskur::log::error("demo_m6: acceptance failed: {}", why);
        done = true;
        quit();
    }

    void pilot(Engine& engine) {
        auto& reg = engine.scene().registry();
        const Transform& t = reg.get<Transform>(hero);
        const Body& b = reg.get<Body>(hero);
        glm::vec2 dir{0.0f, 0.0f};
        ++timer;
        switch (stage) {
        case 0: // South, off the cliff.
            dir = {0.0f, 1.0f};
            if (!b.onGround && t.z < kStart.z - 1.0f) {
                // Falling: the blob lies on the lower ground, not under the cliff's top.
                if (b.groundZ < 1.0f) fellWithShadowBelow = true;
            }
            if (b.onGround && t.z < 1.0f) {
                if (!fellWithShadowBelow) {
                    fail("the blob shadow did not drop to the ground below");
                    break;
                }
                obskur::log::info("demo_m6: fell off the cliff at y {:.1f}; the blob shadow lay "
                                  "on the ground below",
                                  t.y);
                stage = 1;
                timer = 0;
            }
            if (timer > 600) fail("never walked off the cliff");
            break;
        case 1: // East along the stones, through the day.
            dir = timer % 400 < 200 ? glm::vec2{1.0f, 0.0f} : glm::vec2{-1.0f, 0.0f};
            if (engine.scene().environment().timeOfDay - startHour >= 9.0f) {
                const double ms = engine.passMilliseconds("shadows");
                obskur::log::info("demo_m6: the sun went from {:.1f} h to {:.1f} h; the shadows "
                                  "pass took {:.3f} ms",
                                  startHour, engine.scene().environment().timeOfDay, ms);
                if (ms < 0.0) {
                    fail("the shadows pass has no GPU time");
                } else {
                    obskur::log::info("demo_m6: acceptance ok (blob, silhouette and sun "
                                      "shadows through a day)");
                    done = true;
                    quit();
                }
            }
            break;
        default:
            break;
        }
        auto& devices = engine.inputDevices();
        const glm::vec2 stick = (dir.x == 0.0f && dir.y == 0.0f) ? dir : screenOf(dir);
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }

    void step(Engine& engine) {
        auto& scene = engine.scene();
        if (scene.input().pressed("sun_shadows")) {
            scene.environment().terrainShadows = !scene.environment().terrainShadows;
            obskur::log::info("demo_m6: sun shadows {}",
                              scene.environment().terrainShadows ? "on" : "off");
        }
        const float h = scene.environment().timeOfDay;
        const int hh = static_cast<int>(h) % 24;
        const int mm = static_cast<int>((h - std::floor(h)) * 60.0f);
        engine.setOverlayNote(std::format("{:02}:{:02}  sun shadows {} (T)", hh, mm,
                                          scene.environment().terrainShadows ? "on" : "off"));
        if (autopilot && !done) pilot(engine);
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--hour" && i + 1 < args.size()) {
            demo->hour = static_cast<float>(std::strtod(args[++i], nullptr));
        }
    }
    return {
        .title = "ObskurEngine demo M6",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
        .start =
            [demo](Engine& engine) {
                if (!demo->build(engine)) {
                    quit();
                    return;
                }
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
            },
    };
}
