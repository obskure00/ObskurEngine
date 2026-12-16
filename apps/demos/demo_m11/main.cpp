// demo_m11 (roadmap M11.6): game projects. It runs the project template (templates/project, what
// `obskur_cook new` copies) the way obskur_player runs any project folder: game.json names the
// start map, the player prefab, the environment and the start script; the map, prefabs, Lua
// scripts, string table and records all come from the project, over the engine's own assets.
// F2 switches the language between English and German at once.
//
//   demo_m11 [project folder] [--autopilot]
//
// --autopilot walks the player to the welcome sign, reads it, switches to German, checks that
// the same line now reads in German, and logs "demo_m11: acceptance ok".

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "sim/data/strings.hpp"
#include "sim/input/actions.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace {

using obskur::Engine;
using obskur::scene::Transform;

constexpr std::uint16_t kKeyE = 8;
constexpr std::uint16_t kKeyF2 = 59;
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;

bool autopilot = false;

glm::vec2 screenOf(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    return s / std::sqrt(s.x * s.x + s.y * s.y);
}

void quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

struct Pilot {
    int stage = 0;
    int timer = 0;
    bool done = false;
    std::string english;

    void fail(std::string_view why) {
        obskur::log::error("demo_m11: acceptance failed: {}", why);
        done = true;
        quit();
    }

    void step(Engine& engine) {
        auto& devices = engine.inputDevices();
        auto& reg = engine.scene().registry();
        devices.keyUp(kKeyE);
        devices.keyUp(kKeyF2);
        entt::entity player = entt::null;
        for (const auto [e, c] : reg.view<obskur::rpg::PlayerController>().each()) player = e;
        entt::entity sign = entt::null;
        for (const auto [e, s] : reg.view<obskur::rpg::Sign>().each()) sign = e;
        if (player == entt::null || sign == entt::null) {
            fail("the template has no player or no sign");
            return;
        }
        glm::vec2 dir{0.0f, 0.0f};
        ++timer;
        switch (stage) {
        case 0: { // To the sign, until it has the focus; then interact.
            const auto& c = reg.get<obskur::rpg::PlayerController>(player);
            if (c.focus == sign) {
                devices.keyDown(kKeyE);
                stage = 1;
                timer = 0;
                break;
            }
            const Transform& p = reg.get<Transform>(player);
            const Transform& s = reg.get<Transform>(sign);
            const glm::vec2 d{s.x - p.x, s.y - p.y};
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            if (len > 1.0f) dir = d / len;
            if (timer > 900) fail("never reached the sign");
            break;
        }
        case 1: // The sign's line, in English.
            if (engine.scriptLine() == reg.get<obskur::rpg::Sign>(sign).text) {
                english = obskur::localise(engine.scriptLine());
                obskur::log::info("demo_m11: the sign reads \"{}\"", english);
                devices.keyDown(kKeyF2);
                stage = 2;
                timer = 0;
            } else if (timer > 240) {
                fail("the sign's line never showed");
            }
            break;
        case 2: // The same line, in German, after F2.
            if (engine.strings().locale() == "de") {
                const std::string german = obskur::localise(engine.scriptLine());
                obskur::log::info("demo_m11: in German it reads \"{}\"", german);
                if (german == english || german.empty()) {
                    fail("the line did not change language");
                } else {
                    obskur::log::info("demo_m11: acceptance ok (the template ran as a game; "
                                      "its sign read in English and German)");
                    done = true;
                    quit();
                }
            } else if (timer > 60) {
                fail("F2 did not switch to German");
            }
            break;
        default:
            break;
        }
        const glm::vec2 stick = (dir.x == 0.0f && dir.y == 0.0f) ? dir : screenOf(dir);
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }
};

void module(obskur::GameModule& m) {
    m.name = "demo_m11";
    m.start = [](Engine& engine) {
        // F2 (or Back) switches the language.
        obskur::input::Bindings bindings = engine.bindings();
        if (const auto extra = obskur::input::Bindings::fromJson(
                R"({ "actions": { "language": ["key:F2"] }, "axes": {} })")) {
            for (const auto& a : extra->actions) bindings.actions.push_back(a);
        }
        engine.setBindings(bindings);
    };
    m.sceneReady = [](Engine& engine) {
        auto pilot = std::make_shared<Pilot>();
        engine.scene().systems().add(
            obskur::scene::Phase::Ui, "demo_m11", [&engine, pilot](obskur::scene::SystemContext&) {
                if (engine.scene().input().pressed("language")) {
                    const bool german = engine.strings().locale() == "de";
                    engine.setLocale(german ? "en" : "de");
                    obskur::log::info("demo_m11: language {}", engine.strings().locale());
                }
                if (autopilot && !pilot->done) pilot->step(engine);
            });
        obskur::log::info("demo_m11: the project template is running; F2 switches the language");
    };
}

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    for (const char* a : args) {
        if (std::string_view(a) == "--autopilot") autopilot = true;
    }
    return obskur::playerMain(args, &module, OBSKUR_PROJECT_TEMPLATE, OBSKUR_ENGINE_ASSETS);
}
