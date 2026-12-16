// demo_m9 (roadmap M9.7): the M9 showcase, a game's front end. A title screen (New game,
// Options, Quit) over the dusk river of demo_m8 with its music and ambience; New game dissolves
// into play; the pause action (Escape, Start) opens a pause menu (Resume, Options, Title); the
// stock options screen sets the volumes, the video options and the controls, and saves them to
// the preference path, so a rebinding survives a restart.
//
//   demo_m9 [--assets DIR] [--autopilot | --check-restart]
//
// --autopilot drives everything with a gamepad only (CI runs it with --pref-path on a fresh
// folder): it opens the options, binds Jump to West (swapping it with Interact), starts a game,
// walks, jumps with West, pauses, returns to the title, and logs "demo_m9: acceptance ok" when
// every step did what it should and bindings.json holds the rebinding. --check-restart, run
// afterwards on the same --pref-path, logs "demo_m9: restart ok" when the new run starts with
// Jump on West, and quits.

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "app/options_screen.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "sim/anim/animator.hpp"
#include "sim/assets/sound.hpp"
#include "sim/input/rebind.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/audio_source.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "ui/screen.hpp"
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;
namespace input = obskur::input;
namespace ui = obskur::ui;

constexpr const char* kMap = "maps/demo_m8/demo_m8.tmj";
constexpr const char* kPrefabs = "maps/demo_m8/prefabs";
constexpr const char* kRiverSound = "maps/demo_m8/sounds/river.wav";
constexpr const char* kMusic = "maps/demo_m8/sounds/music.wav";
constexpr const char* kPreset = "environments/dusk.json";
constexpr float kHour = 17.9f;
constexpr float kLanternHeight = 18.0f;
// Lua (M10.6): the chapel door's script, in the doorway of the chapel's x wall, and the intro.
constexpr const char* kDoorScript = "scripts/demo_m9/door.lua";
constexpr const char* kIntroScript = "scripts/demo_m9/intro.lua";
constexpr glm::vec2 kDoorway{198.0f, 304.0f};
constexpr const char* kDoorGreeting = "The chapel door creaks open.";
constexpr const char* kIntroFirstLine = "Dusk by the river. The chapel is just up the bank.";
// Where a new game starts: the river bank by the courtyard.
constexpr glm::vec2 kStart{13.0f * 16.0f, 19.8f * 16.0f};

// SDL gamepad buttons.
constexpr std::uint16_t kSouth = 0;
constexpr std::uint16_t kEast = 1;
constexpr std::uint16_t kWest = 2;
constexpr std::uint16_t kStartButton = 6;
constexpr std::uint16_t kRightShoulder = 10;
constexpr std::uint16_t kDpadUp = 11;
constexpr std::uint16_t kDpadDown = 12;
constexpr std::uint16_t kDpadRight = 14;

void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const obskur::physics::Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

void quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

// The gamepad-only autopilot: a list of steps, each run every fixed step until it returns true.
struct Script {
    std::vector<std::function<bool()>> ops;
    std::size_t at = 0;
    int timer = 0;
    bool failed = false;

    void run() {
        while (at < ops.size() && ops[at]()) {
            ++at;
            timer = 0;
        }
    }
    bool finished() const { return at >= ops.size(); }
};

struct Demo {
    bool autopilot = false;
    bool checkRestart = false;
    entt::entity hero = entt::null;
    entt::entity lantern = entt::null;
    entt::entity door = entt::null;
    bool playing = false;
    Script script;
    glm::vec2 walkFrom{0.0f, 0.0f};
    bool jumped = false;
    bool introSpoke = false;
    bool done = false;

    glm::vec3 ground(const obskur::scene::Scene& scene, glm::vec2 at, float above) const {
        const glm::ivec2 cell{static_cast<int>(std::floor(at.x / 16.0f)),
                              static_cast<int>(std::floor(at.y / 16.0f))};
        const auto z = scene.map().contains(cell) ? obskur::world::surfaceZ(scene.map(), cell, at)
                                                  : std::nullopt;
        return {at, z.value_or(0.0f) + above};
    }

    bool build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = kPrefabs})) return false;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        for (const entt::entity e : reg.view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m9: the map has no hero");
            return false;
        }
        std::string error;
        if (!engine.loadEnvironment(kPreset, &error)) {
            obskur::log::error("demo_m9: {}", error);
            return false;
        }
        obskur::scene::Environment& env = scene.environment();
        env.dayMinutes = 0.0f;
        env.timeOfDay = kHour;
        env.fogDensity = 0.0f;
        env.music = kMusic;
        obskur::scene::applyCycle(env);

        // The river murmurs along its bed.
        const auto river = engine.assets().load<obskur::assets::SoundFile>(kRiverSound);
        scene.holdAsset(river);
        for (const float y : {8.0f, 20.0f}) {
            reg.emplace<obskur::scene::AudioSource>(
                scene.spawn(ground(scene, {3.5f * 16.0f, y * 16.0f}, 0.0f)),
                obskur::scene::AudioSource{.sound = river.id(),
                                           .bus = obskur::scene::AudioBus::Ambience,
                                           .volume = 0.7f,
                                           .loop = true,
                                           .minDistance = 24.0f,
                                           .maxDistance = 200.0f});
        }

        scene.teleport(hero, ground(scene, kStart, 0.0f));
        const Transform& start = reg.get<Transform>(hero);
        lantern = scene.spawn({start.x, start.y, start.z + kLanternHeight});
        reg.emplace<obskur::scene::Light>(
            lantern, obskur::scene::Light{
                         .color = {190, 210, 255, 255}, .intensity = 0.5f, .radius = 40.0f});
        reg.emplace_or_replace<obskur::scene::Name>(hero, obskur::scene::Name{"hero"});
#if OBSKUR_SCRIPTING
        // The chapel door, in Lua: a trigger in the doorway, a light inside it, and its script.
        door = scene.spawn(ground(scene, kDoorway, 0.0f));
        reg.emplace<obskur::scene::Name>(door, obskur::scene::Name{"chapel door"});
        reg.emplace<obskur::physics::Trigger>(
            door,
            obskur::physics::Trigger{.halfExtents = {8.0f, 8.0f}, .bottom = 0.0f, .top = 24.0f});
        reg.emplace<obskur::scene::Light>(
            door,
            obskur::scene::Light{.color = {255, 170, 90, 255}, .intensity = 0.2f, .radius = 36.0f});
        reg.emplace<obskur::script::Script>(door, obskur::script::Script{.path = kDoorScript});
#endif
        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        scene.updateZones();
        return true;
    }

    // The title: the world runs behind it (the water, the fireflies, the music); the menu takes
    // the input, so the hero stands still.
    void pushTitle(Engine& engine) {
        playing = false;
        ui::Screen& title = engine.uiStack().push("title");
        title.closeOnCancel = false;
        title.anchor = ui::Anchor::Bottom;
        title.margin = {.bottom = 10};
        ui::Container& root = title.root();
        root.background = "panel";
        root.align = ui::Align::Centre;
        root.add<ui::Label>("title.name", "[wave]ObskurEngine[/wave]").colour = "title";
        root.add<ui::Label>("title.sub", "the dusk river").colour = "textDisabled";
        root.add<ui::Button>("title.new", "New game", [this, &engine] { newGame(engine); });
        root.add<ui::Button>("title.options", "Options",
                             [&engine] { obskur::pushOptionsScreen(engine); });
        root.add<ui::Button>("title.quit", "Quit", [] { quit(); });
    }

    void newGame(Engine& engine) {
        if (engine.transitioning()) return;
        engine.transition({.kind = Engine::TransitionKind::Dissolve, .seconds = 0.8f},
                          [this](Engine& e) {
                              while (!e.uiStack().empty()) e.uiStack().pop();
                              auto& scene = e.scene();
                              scene.teleport(hero, ground(scene, kStart, 0.0f));
                              playing = true;
#if OBSKUR_SCRIPTING
                              // The intro talks while the game fades in (M10.6).
                              if (auto* scripts = e.scripts()) {
                                  if (const auto code = e.assets().vfs().readText(kIntroScript)) {
                                      scripts->startChunk(*code, std::string("@") + kIntroScript);
                                  }
                              }
#endif
                          });
    }

    void toTitle(Engine& engine) {
        if (engine.transitioning()) return;
        engine.transition({.kind = Engine::TransitionKind::Fade, .seconds = 0.6f},
                          [this](Engine& e) {
                              while (!e.uiStack().empty()) e.uiStack().pop();
                              pushTitle(e);
                          });
    }

    void pushPause(Engine& engine) {
        ui::Screen& pause = engine.uiStack().push("pause");
        pause.modal = true;
        pause.pausesWorld = true;
        ui::Container& root = pause.root();
        root.background = "panel";
        root.align = ui::Align::Centre;
        root.add<ui::Label>("pause.title", "Paused").colour = "title";
        root.add<ui::Button>("pause.resume", "Resume", [&engine] { engine.uiStack().popLater(); });
        root.add<ui::Button>("pause.options", "Options",
                             [&engine] { obskur::pushOptionsScreen(engine); });
        root.add<ui::Button>("pause.title_screen", "Title", [this, &engine] { toTitle(engine); });
    }

    void step(Engine& engine) {
        if (hero == entt::null || !engine.scene().registry().valid(hero)) return;
        auto& scene = engine.scene();
        const Transform& t = scene.registry().get<Transform>(hero);
        Transform& l = scene.registry().get<Transform>(lantern);
        l.x = t.x;
        l.y = t.y;
        l.z = t.z + kLanternHeight;

        if (playing && engine.uiStack().empty() && !engine.transitioning() &&
            scene.input().pressed("pause")) {
            pushPause(engine);
        }
        if (engine.scriptLine() == kIntroFirstLine) introSpoke = true;
        if (autopilot && !done) {
            script.run();
            if (script.finished()) {
                accept(engine);
                done = true;
            }
        }
    }

    // --- the autopilot -------------------------------------------------------------------------

    void tap(Engine& engine, std::uint16_t button, std::function<void()> afterLatch = {}) {
        // Pressed in this step's hook, latched (and seen by the menus) in the next step;
        // released then, and the next op starts a step later.
        auto phase = std::make_shared<int>(0);
        script.ops.push_back([&engine, button, phase, afterLatch] {
            switch ((*phase)++) {
            case 0:
                engine.inputDevices().gamepadButton(button, true);
                return false;
            case 1:
                if (afterLatch) afterLatch();
                engine.inputDevices().gamepadButton(button, false);
                return false;
            default:
                *phase = 0;
                return true;
            }
        });
    }
    void wait(int steps) {
        script.ops.push_back([this, steps] { return ++script.timer >= steps; });
    }
    void waitFor(const char* what, std::function<bool()> ready, int limit = 300) {
        script.ops.push_back([this, what, ready, limit] {
            if (ready()) return true;
            if (++script.timer < limit) return false;
            obskur::log::error("demo_m9: timed out waiting for {}", what);
            script.failed = true;
            return true;
        });
    }
    void check(const char* what, std::function<bool()> ok) {
        script.ops.push_back([this, what, ok] {
            if (ok()) {
                obskur::log::info("demo_m9: ok: {}", what);
            } else {
                obskur::log::error("demo_m9: failed: {}", what);
                script.failed = true;
            }
            return true;
        });
    }

    std::string topName(Engine& engine) const {
        const ui::Screen* top = engine.uiStack().top();
        return top != nullptr ? top->name() : std::string();
    }
    std::string focusId(Engine& engine) const {
        const ui::Screen* top = engine.uiStack().top();
        return top != nullptr && top->focus() != nullptr ? top->focus()->id() : std::string();
    }

    void writeScript(Engine& engine) {
        Engine* e = &engine;
        wait(30);
        check("the title has focus on New game",
              [this, e] { return topName(*e) == "title" && focusId(*e) == "title.new"; });
        // Options: bind Jump to West with the gamepad.
        tap(engine, kDpadDown);
        tap(engine, kSouth);
        check("Options opens the options screen", [this, e] { return topName(*e) == "options"; });
        tap(engine, kRightShoulder);
        tap(engine, kRightShoulder);
        check("the shoulder button reaches the Controls tab",
              [this, e] { return focusId(*e) == "options.tabs.tab2"; });
        for (int i = 0; i < 5; ++i) tap(engine, kDpadDown);
        check("Jump is focused", [this, e] { return focusId(*e) == "options.slot.jump"; });
        tap(engine, kSouth);
        check("South asks for a control", [this, e] { return topName(*e) == "rebind"; });
        wait(10);
        tap(engine, kWest);
        check("West is Jump's gamepad control now, and South is Interact's", [e] {
            return input::slotControl(e->bindings(), "jump", input::ControlKind::Gamepad) ==
                       input::parseSource("pad:West") &&
                   input::slotControl(e->bindings(), "interact", input::ControlKind::Gamepad) ==
                       input::parseSource("pad:South");
        });
        tap(engine, kEast);
        check("East closes the options, back on the title", [this, e] {
            return topName(*e) == "title" &&
                   std::filesystem::exists(std::filesystem::path(e->prefPath()) / "bindings.json");
        });
        // New game: a dissolve into play.
        tap(engine, kDpadUp);
        tap(engine, kSouth);
        check("New game starts a transition", [e] { return e->transitioning(); });
        waitFor("the game to start",
                [this, e] { return playing && e->uiStack().empty() && !e->transitioning(); });
        // Walk along the bank with the d-pad, then jump with West.
        script.ops.push_back([this, e] {
            const Transform& t = e->scene().registry().get<Transform>(hero);
            walkFrom = {t.x, t.y};
            e->inputDevices().gamepadButton(kDpadRight, true);
            return true;
        });
        wait(45);
        script.ops.push_back([e] {
            e->inputDevices().gamepadButton(kDpadRight, false);
            return true;
        });
        check("the d-pad walks the hero", [this, e] {
            const Transform& t = e->scene().registry().get<Transform>(hero);
            return glm::length(glm::vec2(t.x, t.y) - walkFrom) > 10.0f;
        });
        wait(10);
        tap(engine, kWest, [this, e] { jumped = e->scene().input().pressed("jump"); });
        check("West jumps", [this] { return jumped; });
        wait(30);
#if OBSKUR_SCRIPTING
        // The Lua parts (M10.6): the intro spoke; stepping into the chapel doorway runs the door
        // script, which greets the hero and lights the doorway.
        check("the intro cutscene speaks", [this] { return introSpoke; });
        script.ops.push_back([this, e] {
            e->scene().teleport(hero, ground(e->scene(), kDoorway + glm::vec2{0.0f, 4.0f}, 0.0f));
            return true;
        });
        waitFor("the door's greeting", [e] { return e->scriptLine() == kDoorGreeting; });
        check("the door script lit the doorway", [this, e] {
            return e->scene().registry().get<obskur::scene::Light>(door).intensity > 1.0f &&
                   e->scripts()->failedCount() == 0;
        });
        script.ops.push_back([this, e] {
            e->scene().teleport(hero, ground(e->scene(), kStart, 0.0f));
            return true;
        });
        wait(10);
#endif
        // Pause, then back to the title.
        tap(engine, kStartButton);
        check("Start pauses the world",
              [this, e] { return topName(*e) == "pause" && e->worldPaused(); });
        tap(engine, kDpadDown);
        tap(engine, kDpadDown);
        check("Title is focused", [this, e] { return focusId(*e) == "pause.title_screen"; });
        tap(engine, kSouth);
        waitFor("the title", [this, e] { return topName(*e) == "title" && !e->transitioning(); });
        check("music and ambience play", [e] {
            const obskur::audio::Soundscape* sounds = e->soundscape();
            return sounds != nullptr && sounds->music() == kMusic &&
                   !e->scene().zonedMix("ambience").empty();
        });
        check("bindings.json keeps the rebinding", [e] {
            std::ifstream f(std::filesystem::path(e->prefPath()) / "bindings.json");
            const std::string text{std::istreambuf_iterator<char>(f), {}};
            const auto b = input::Bindings::fromJson(text);
            return b && input::slotControl(*b, "jump", input::ControlKind::Gamepad) ==
                            input::parseSource("pad:West");
        });
    }

    void accept(Engine& engine) const {
        if (!script.failed && !engine.prefPath().empty() &&
            obskur::gfx::debugCounters().errors == 0) {
            obskur::log::info("demo_m9: acceptance ok (title, options, rebinding, play and pause "
                              "with a gamepad only)");
        } else {
            obskur::log::error("demo_m9: acceptance failed{}",
                               engine.prefPath().empty() ? " (no --pref-path)" : "");
        }
        quit();
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    std::string assets = OBSKUR_DEMO_ASSETS;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--check-restart") demo->checkRestart = true;
        if (a == "--assets" && i + 1 < args.size()) assets = args[++i];
    }
    return {
        .title = "ObskurEngine demo M9",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.06f, 0.055f, 0.1f, 1.0f},
        .assets = {.folders = {assets}},
        .start =
            [demo](Engine& engine) {
                if (!demo->build(engine)) return;
                if (demo->checkRestart) {
                    const auto jump =
                        input::slotControl(engine.bindings(), "jump", input::ControlKind::Gamepad);
                    if (jump == input::parseSource("pad:West")) {
                        obskur::log::info("demo_m9: restart ok (Jump is still on West)");
                    } else {
                        obskur::log::error("demo_m9: restart failed: Jump is on {}",
                                           jump ? input::sourceName(*jump) : "nothing");
                    }
                    quit();
                    return;
                }
                demo->pushTitle(engine);
                if (demo->autopilot) demo->writeScript(engine);
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                obskur::log::info("demo_m9: title screen{}",
                                  demo->autopilot ? ", gamepad autopilot on" : "");
            },
    };
}
