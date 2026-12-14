// demo_m3 (roadmap M3.8): the M3 demo. A character on the multi-level map of demo_m2, driven by
// the input actions (WASD or arrows, Space to jump, or a gamepad), moved by the physics layer
// (Box2D in xy, the height rules and vertical solver in z) and followed by the scene's camera
// rig with a deadzone and lookahead. F1 shows the overlay; its "Collision with z-spans" box draws
// the physics shapes with their heights.
//
//   demo_m3 [--autopilot] [--physics] [--record FILE | --replay FILE]
//           [--camera-mode pixel|smooth] [--frames N | --steps N] [--capture-frames]
//
// --record (with --autopilot) writes the input of every fixed step to FILE (roadmap M3.9) when
// the autopilot is done; --replay plays such a file back instead of reading the devices. Both log
// the state hash every 60 steps, so a recorded run and its replay can be compared line by line (CI
// does, with the final frame's hash from --capture-frames).
//
// --autopilot drives the stick and the jump button itself: it walks to the plateau's cliff,
// jumps onto the ledge, walks off the cliff and strolls east, logging each step and finally
// "demo_m3: acceptance ok" (CI runs it). --physics turns the debug draw on at start.

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include "../common/demo_terrain.hpp"

#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace {

using obskur::Engine;
using obskur::physics::Body;
using obskur::scene::Facing;
using obskur::scene::PlayerControl;
using obskur::scene::Sprite;
using obskur::scene::Transform;
namespace devart = obskur::devart;

// Gamepad codes as SDL numbers them (platform/input_events.cpp checks them against SDL).
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
constexpr std::uint16_t kPadSouth = 0;

// The hero starts on the east–west dirt path, south of the plateau's cliff (level 1, z = 16,
// whose south face runs along y = 288 here).
constexpr glm::vec3 kStart{360.0f, 368.0f, 0.0f};
constexpr float kCliffTop = 16.0f;

// The screen direction of a world direction on the ground (§4.1): what the stick must point at.
glm::vec2 screenOf(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    return s / std::sqrt(s.x * s.x + s.y * s.y);
}

// Drives the gamepad like a player would, one fixed step at a time, and checks the M3
// acceptance: walking, jumping onto a ledge and falling off a cliff.
class Autopilot {
public:
    // Called after each fixed step: reads the hero, sets the stick and button for the next one.
    bool finished() const { return stage_ == Stage::Done || stage_ == Stage::Failed; }

    void step(Engine& engine, entt::entity hero) {
        auto& devices = engine.inputDevices();
        const Transform& t = engine.scene().registry().get<Transform>(hero);
        const Body& b = engine.scene().registry().get<Body>(hero);
        ++steps_;
        devices.gamepadButton(kPadSouth, false);
        glm::vec2 dir{0.0f, 0.0f};
        switch (stage_) {
        case Stage::ToCliff:
            dir = {0.0f, -1.0f}; // north, at the cliff
            stuck_ = std::abs(t.y - lastY_) < 0.05f ? stuck_ + 1 : 0;
            if (stuck_ >= 3 && b.onGround) {
                obskur::log::info("demo_m3: blocked by the cliff at y {:.1f}, z {:.1f}; jumping",
                                  t.y, t.z);
                devices.gamepadButton(kPadSouth, true);
                stage_ = Stage::Jumping;
                left_ = 5;
            }
            break;
        case Stage::Jumping:
            dir = {0.0f, -1.0f};
            if (--left_ < 0 && b.onGround) {
                if (t.z >= kCliffTop - 0.01f) {
                    obskur::log::info("demo_m3: jumped onto the ledge, z {:.1f}", t.z);
                    jumped_ = true;
                    stage_ = Stage::OnPlateau;
                    left_ = 30;
                } else if (++attempts_ < 3) {
                    stage_ = Stage::ToCliff; // try again
                } else {
                    fail("the jump never reached the ledge");
                }
            }
            break;
        case Stage::OnPlateau:
            dir = {0.0f, -1.0f};
            if (--left_ <= 0) {
                stage_ = Stage::WalkOff;
                topZ_ = t.z;
            }
            break;
        case Stage::WalkOff:
            dir = {0.0f, 1.0f}; // south, off the cliff
            if (!b.onGround) stage_ = Stage::Falling;
            if (steps_ > 900) fail("never walked off the cliff");
            break;
        case Stage::Falling:
            dir = {0.0f, 1.0f};
            if (b.onGround) {
                if (t.z < topZ_ - kCliffTop + 0.01f) {
                    obskur::log::info("demo_m3: fell off the cliff from z {:.1f} to z {:.1f}",
                                      topZ_, t.z);
                    fell_ = true;
                    stage_ = Stage::Stroll;
                    left_ = 90;
                } else {
                    fail("landed without falling");
                }
            }
            break;
        case Stage::Stroll:
            dir = {1.0f, 0.0f}; // east along the path; the camera follows
            if (--left_ <= 0) {
                stage_ = Stage::Done;
                dir = {0.0f, 0.0f}; // the controls rest from the next step on, as after a replay
                if (jumped_ && fell_) {
                    obskur::log::info("demo_m3: acceptance ok (walked, jumped onto a ledge, fell "
                                      "off a cliff) at ({:.1f}, {:.1f}, {:.1f}), camera ({:.1f}, "
                                      "{:.1f})",
                                      t.x, t.y, t.z, engine.scene().camera().position().x,
                                      engine.scene().camera().position().y);
                }
            }
            break;
        case Stage::Done:
        case Stage::Failed:
            break;
        }
        lastY_ = t.y;
        const glm::vec2 stick = (dir.x == 0.0f && dir.y == 0.0f) ? dir : screenOf(dir);
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }

private:
    enum class Stage : std::uint8_t {
        ToCliff,
        Jumping,
        OnPlateau,
        WalkOff,
        Falling,
        Stroll,
        Done,
        Failed
    };
    void fail(std::string_view why) {
        obskur::log::error("demo_m3: acceptance failed: {}", why);
        stage_ = Stage::Failed;
    }

    Stage stage_ = Stage::ToCliff;
    int steps_ = 0;
    int left_ = 0;
    int stuck_ = 0;
    int attempts_ = 0;
    float lastY_ = 0.0f;
    float topZ_ = 0.0f;
    bool jumped_ = false;
    bool fell_ = false;
};

struct Demo {
    bool autopilot = false;
    bool physics = false;
    std::string recordPath;
    std::string replayPath;
    entt::entity hero = entt::null;
    Autopilot pilot;

    void build(Engine& engine) {
        const std::optional<demo::Art> art = demo::loadArt(engine);
        if (!art) return;
        engine.setTerrain(demo::buildMap(), demo::style(), art->tiles); // the scene's map too
        // Sprite::image = row · 4 + frame: the character sheet's 4 directions × 4 walk frames.
        for (int dir = 0; dir < 4; ++dir) {
            for (int frame = 0; frame < 4; ++frame) {
                engine.spriteImages().push_back(demo::characterFrame(art->character, dir, frame));
            }
        }

        obskur::scene::Scene& scene = engine.scene();
        hero = scene.spawn(kStart);
        auto& reg = scene.registry();
        reg.emplace<Body>(hero, Body{.radius = 4.0f, .height = 24.0f});
        reg.emplace<PlayerControl>(hero);
        reg.emplace<Sprite>(
            hero, Sprite{.image = 0,
                         .pivot = {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1}});
        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Animation, "hero animation",
                            [](obskur::scene::SystemContext& ctx) { animate(ctx); });
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        engine.setPhysicsDebugDraw(physics);
        if (!replayPath.empty()) {
            std::string error;
            auto recording = obskur::input::InputRecording::load(replayPath, &error);
            if (!recording) {
                obskur::log::error("demo_m3: cannot replay {}: {}", replayPath, error);
            } else {
                obskur::log::info("demo_m3: replaying {} steps from {}", recording->size(),
                                  replayPath);
                engine.playRecording(std::move(*recording));
                autopilot = false;
            }
        }
        if (!recordPath.empty()) engine.startRecording();
        obskur::log::info("demo_m3: hero at ({}, {}, {}), {} wall shapes{}", kStart.x, kStart.y,
                          kStart.z, scene.physics().wallShapeCount(),
                          autopilot ? ", autopilot on" : "");
    }

    // Walk frames while moving on the ground; the facing picks the sheet's row.
    static void animate(obskur::scene::SystemContext& ctx) {
        constexpr std::uint64_t kStepsPerFrame = devart::kCharacterFrameMs * 60 / 1000;
        for (auto [e, control, body, sprite] :
             ctx.registry.view<const PlayerControl, const Body, Sprite>().each()) {
            const int row = static_cast<int>(control.facing);
            const bool walking = control.moving && body.onGround;
            const int frame = walking ? static_cast<int>((ctx.step / kStepsPerFrame) % 4) : 0;
            sprite.image = static_cast<std::uint32_t>(row * 4 + frame);
        }
    }

    void saveRecording(Engine& engine) {
        if (!engine.recording()) return;
        const obskur::input::InputRecording r = engine.stopRecording();
        if (r.save(recordPath)) {
            obskur::log::info("demo_m3: recorded {} steps to {}", r.size(), recordPath);
        } else {
            obskur::log::error("demo_m3: cannot write {}", recordPath);
        }
    }

    void step(Engine& engine) {
        if (autopilot) pilot.step(engine, hero);
        if (autopilot && pilot.finished()) saveRecording(engine);
        const std::uint64_t steps = engine.scene().stepCount();
        if (steps > 0 && steps % 60 == 0) {
            obskur::log::info("demo_m3: step {} state hash {:016x}", steps,
                              obskur::scene::stateHash(engine.scene()));
        }
        const auto& reg = engine.scene().registry();
        const Transform& t = reg.get<Transform>(hero);
        const Body& b = reg.get<Body>(hero);
        engine.setOverlayNote(std::format("Hero ({:.1f}, {:.1f}, {:.1f}) {} ground {:.1f}", t.x,
                                          t.y, t.z, b.onGround ? "on ground" : "in the air",
                                          b.groundZ));
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--physics") demo->physics = true;
        if (a == "--record" && i + 1 < args.size()) demo->recordPath = args[++i];
        if (a == "--replay" && i + 1 < args.size()) demo->replayPath = args[++i];
    }
    return {
        .title = "ObskurEngine demo M3",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f}, // dusk violet
        .render = {},
        .start =
            [demo](Engine& engine) {
                demo->build(engine);
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                demo->step(engine); // the stick for the first step
            },
    };
}
