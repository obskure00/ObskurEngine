// demo_m13 (roadmap M13.7): the M13 showcase, a two-map dungeon on demo_m4's tiles
// (assets/maps/demo_m13). The hero and a companion, Mira, enter the crypt's upper hall: a
// skeleton patrols from the hall up a ramp onto the gallery and back, two more guard the
// gallery. Stairs lead down to the vault, where the Warden (a boss with a second phase) waits.
// Spawners never respawn, so the cleared crypt stays cleared on the way back.
//
//   J (pad East): slash · Tab: switch the leader between the hero and Mira
//   The minimap is in the top-right corner; the boss bar shows while the Warden fights.
//
//   demo_m13 [--autopilot]
//
// --autopilot switches the leader to Mira and back, clears the hall (walking the navigation
// grid up to the gallery), takes the stairs down with Mira, defeats the Warden, climbs back,
// checks that nothing respawned on either floor and logs "demo_m13: acceptance ok".

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"
#include "tools/devart/devart.hpp"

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
using obskur::physics::Body;
using obskur::scene::Sprite;
using obskur::scene::Transform;
namespace devart = obskur::devart;
namespace rpg = obskur::rpg;
using obskur::assets::Image;

constexpr std::string_view kUpper = "maps/demo_m13/crypt_upper.tmj";
constexpr std::string_view kLower = "maps/demo_m13/crypt_lower.tmj";

// Keyboard scancodes and gamepad codes as SDL numbers them.
constexpr std::uint16_t kKeyJ = 13;
constexpr std::uint16_t kKeyTab = 43;
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;

constexpr float kT = 16.0f;
glm::vec3 cell(float cx, float cy, float z = 0.0f) {
    return {cx * kT, cy * kT, z};
}

Image crop(const Image& sheet, glm::ivec2 pos, glm::ivec2 size) {
    Image out(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) out.set(x, y, sheet.at(pos.x + x, pos.y + y));
    }
    return out;
}

rpg::StatDef stat(std::string id, double value, bool resource = false, bool death = false) {
    rpg::StatDef d;
    d.id = std::move(id);
    d.value = value;
    d.resource = resource;
    d.deathAtZero = death;
    d.max = 1.0e6;
    return d;
}

rpg::AbilityDef areaAbility(std::string id, double radius, double offset, double cooldown,
                            double startup) {
    rpg::AbilityDef d;
    d.id = std::move(id);
    d.effects = "area";
    d.areaRadius = radius;
    d.areaOffset = offset;
    d.cooldown = cooldown;
    d.startup = startup;
    d.active = 0.05;
    d.recovery = 0.15;
    return d;
}

rpg::BrainDef brain(std::string id, std::string calm, std::string abilities, std::string ranges) {
    rpg::BrainDef d;
    d.id = std::move(id);
    d.calm = std::move(calm);
    d.combat = "chase";
    d.abilities = std::move(abilities);
    d.ranges = std::move(ranges);
    d.strafeTime = 0.3;
    d.searchTime = 1.0;
    d.leash = 200.0;
    return d;
}

rpg::EnemyDef enemy(std::string id, std::string brainId, std::string stats) {
    rpg::EnemyDef d;
    d.id = id;
    d.prefab = std::move(id);
    d.brain = std::move(brainId);
    d.stats = std::move(stats);
    d.experience = 10;
    return d;
}

// The walk cycle's row and frame for an actor's motion.
struct Look {
    glm::u8vec4 tint{255, 255, 255, 255};
    int row = 2; // the facing, as the sheet's rows go
};

struct Demo {
    bool autopilot = false;

    entt::entity hero = entt::null;
    entt::entity mira = entt::null;
    std::uint32_t frames[4][4]{};

    std::shared_ptr<const rpg::StatSheet> sheet;
    std::shared_ptr<const rpg::AbilityLibrary> abilities;
    std::shared_ptr<const rpg::NavGrid> grid;
    std::unique_ptr<rpg::HitboxSystem> hitboxes;
    std::unique_ptr<rpg::CombatSystem> combat;
    std::unique_ptr<rpg::AbilitySystem> abilitySystem;
    std::unique_ptr<rpg::PerceptionSystem> perception;
    std::unique_ptr<rpg::BrainSystem> brains;
    std::unique_ptr<rpg::EnemySystem> enemies;
    std::unique_ptr<rpg::Party> party;
    std::string gridFor; // the map the grid was built for

    // Autopilot state.
    int stage = 0;
    int timer = 0;
    bool failed = false;
    bool done = false;
    int defeated = 0;
    bool bossPhase = false;
    int miraHits = 0;
    std::vector<glm::vec3> route; // the autopilot's path
    std::size_t routeAt = 0;
    glm::vec3 routeGoal{-1.0e9f};

    void onDefeated(const rpg::EnemyDefeated& d) {
        ++defeated;
        obskur::log::info("demo_m13: {} defeated ({} so far)", d.enemy, defeated);
    }
    void onBossPhase(const rpg::BossPhase&) { bossPhase = true; }
    void onDamaged(const rpg::Damaged& d) {
        if (d.attacker == mira) ++miraHits;
    }

    entt::entity actor(Engine& engine, glm::vec3 at, glm::u8vec4 tint, std::string_view faction,
                       double hp) {
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        const entt::entity e = scene.spawn(at);
        Body body;
        body.radius = 4.0f;
        body.height = 24.0f;
        reg.emplace_or_replace<Body>(e, body);
        reg.emplace_or_replace<Sprite>(
            e, Sprite{.image = frames[2][0],
                      .pivot = {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1},
                      .tint = tint});
        reg.emplace_or_replace<Look>(e, Look{tint});
        rpg::StatBlock block(sheet);
        block.setBase("hp", hp);
        block.setCurrent("hp", hp);
        reg.emplace_or_replace<rpg::Stats>(e, rpg::Stats{std::move(block)});
        reg.emplace_or_replace<rpg::Faction>(e, rpg::Faction{std::string(faction)});
        reg.emplace_or_replace<rpg::Hurtbox>(e).iframes = 0.3f;
        reg.emplace_or_replace<rpg::Attacker>(e);
        return e;
    }

    bool build(Engine& engine) {
        const devart::Output sheets = devart::generate(devart::kDefaultSeed);
        for (int dir = 0; dir < 4; ++dir) {
            for (int frame = 0; frame < 4; ++frame) {
                frames[dir][frame] = engine.addSpriteImage(
                    std::format("demo_m13/walker_{}_{}", dir, frame),
                    crop(sheets.character,
                         {frame * devart::kCharacterFrame.x, dir * devart::kCharacterFrame.y},
                         devart::kCharacterFrame));
            }
        }
        obskur::input::Bindings bindings = engine.bindings();
        const auto extra = obskur::input::Bindings::fromJson(R"({
          "actions": { "switch": ["key:Tab"] }, "axes": {} })");
        if (extra) {
            for (const auto& a : extra->actions) bindings.actions.push_back(a);
        }
        engine.setBindings(bindings);

        // Rules.
        auto statSheet = rpg::StatSheet::build(
            std::vector<rpg::StatDef>{stat("hp", 60.0, true, true), stat("attack", 10.0),
                                      stat("defence", 0.0), stat("crit", 0.0)});
        if (!statSheet) return false;
        sheet = std::make_shared<const rpg::StatSheet>(std::move(*statSheet));
        std::vector<std::string> errors;
        auto abilityLib = rpg::AbilityLibrary::build(
            std::vector<rpg::AbilityDef>{areaAbility("slash", 12.0, 12.0, 0.35, 0.05),
                                         areaAbility("claw", 10.0, 10.0, 1.2, 0.3),
                                         areaAbility("smash", 16.0, 10.0, 2.0, 0.5)},
            std::vector<rpg::ProjectileDef>{}, &errors, sheet.get());
        if (!abilityLib) {
            obskur::log::error("demo_m13: abilities: {}", errors.empty() ? "?" : errors.front());
            return false;
        }
        abilities = std::make_shared<const rpg::AbilityLibrary>(std::move(*abilityLib));
        std::vector<rpg::FactionDef> factionDefs(2);
        factionDefs[0].id = "player";
        factionDefs[1].id = "monsters";
        auto factionTable = rpg::FactionTable::build(factionDefs);
        if (!factionTable) return false;
        const auto factions = std::make_shared<const rpg::FactionTable>(std::move(*factionTable));
        auto rules = rpg::DamageRules::make({});
        if (!rules) return false;

        std::vector<rpg::BrainDef> brainDefs{
            brain("ally", "follow", "slash", "slash 0-18"),
            brain("patroller", "patrol", "claw", "claw 0-16"),
            brain("grunt", "guard", "claw", "claw 0-16"),
            brain("warden", "guard", "smash 2, claw 1", "smash 0-20, claw 0-16"),
            brain("warden_rage", "guard", "smash 1, claw 2", "smash 0-20, claw 0-16")};
        brainDefs[0].leash = 120.0;
        brainDefs[4].strafeTime = 0.0;
        auto brainLib = rpg::BrainLibrary::build(brainDefs, &errors);
        if (!brainLib) {
            obskur::log::error("demo_m13: brains: {}", errors.empty() ? "?" : errors.front());
            return false;
        }
        std::vector<rpg::EnemyDef> enemyDefs{enemy("skeleton_patrol", "patroller", "hp 24"),
                                             enemy("skeleton", "grunt", "hp 24"),
                                             enemy("warden", "warden", "hp 120, attack 6")};
        enemyDefs[2].boss = true;
        enemyDefs[2].name = "The Warden";
        enemyDefs[2].phases = "0.5 warden_rage";
        auto enemyLib = rpg::EnemyLibrary::build(enemyDefs, {}, &errors);
        if (!enemyLib) {
            obskur::log::error("demo_m13: enemies: {}", errors.empty() ? "?" : errors.front());
            return false;
        }

        // Systems.
        obskur::scene::Scene& scene = engine.scene();
        rpg::addStatusSystems(scene);
        rpg::addStatSystems(scene);
        rpg::addPlayerController(scene);
        abilitySystem = std::make_unique<rpg::AbilitySystem>(scene, abilities, factions);
        combat = std::make_unique<rpg::CombatSystem>(scene, std::move(*rules));
        hitboxes = std::make_unique<rpg::HitboxSystem>(scene, factions);
        perception = std::make_unique<rpg::PerceptionSystem>(scene, factions);
        brains = std::make_unique<rpg::BrainSystem>(
            scene, std::make_shared<const rpg::BrainLibrary>(std::move(*brainLib)), nullptr,
            abilitySystem.get());
        rpg::addSteering(scene);
        enemies = std::make_unique<rpg::EnemySystem>(
            scene, std::make_shared<const rpg::EnemyLibrary>(std::move(*enemyLib)), sheet, nullptr,
            &engine.world());
        enemies->spawnPrefab = [this, &engine](std::string_view prefab, glm::vec3 at) {
            const bool boss = prefab == "warden";
            const entt::entity e = actor(
                engine, at, boss ? glm::u8vec4{230, 110, 90, 255} : glm::u8vec4{220, 220, 200, 255},
                "monsters", 24.0);
            auto& reg = engine.scene().registry();
            auto& known = reg.emplace<rpg::Abilities>(e);
            known.known = boss ? "smash claw" : "claw";
            reg.emplace<rpg::Poise>(e);
            reg.emplace<rpg::Perception>(e).sightRange = 96.0f;
            if (prefab == "skeleton_patrol") {
                // From the hall up the ramp onto the gallery and back down.
                rpg::Brain b;
                b.patrol = "88 152; 184 108; 184 70 16; 152 40 16; 184 70 16";
                reg.emplace<rpg::Brain>(e, b);
            }
            return e;
        };
        scene.events().sink<rpg::EnemyDefeated>().connect<&Demo::onDefeated>(*this);
        scene.events().sink<rpg::BossPhase>().connect<&Demo::onBossPhase>(*this);
        scene.events().sink<rpg::Damaged>().connect<&Demo::onDamaged>(*this);
        scene.systems().add(obskur::scene::Phase::Animation, "demo_m13 looks",
                            [this](obskur::scene::SystemContext& ctx) { looks(ctx); });

        // The map, then the party at its gate.
        if (!engine.loadMap(kUpper)) return false;
        mapChanged(engine);
        auto& reg = scene.registry();
        hero = actor(engine, cell(2.5f, 10.5f), {255, 255, 255, 255}, "player", 160.0);
        auto& heroAbilities = reg.emplace<rpg::Abilities>(hero);
        heroAbilities.known = "slash";
        heroAbilities.bindings = "attack slash";
        mira = actor(engine, cell(1.5f, 11.5f), {150, 230, 160, 255}, "player", 120.0);
        reg.emplace<rpg::Abilities>(mira).known = "slash";
        reg.emplace<rpg::Perception>(mira).sightRange = 96.0f;
        reg.emplace<rpg::PartyMember>(
            mira, rpg::PartyMember{.name = "Mira", .brain = "ally", .spacing = 18.0f});
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        party = std::make_unique<rpg::Party>(scene);
        party->join(hero);
        party->join(mira);
        engine.placeAtSpawn(hero, "start");

        obskur::HudDesc hud;
        hud.enabled = true;
        hud.bars = {{"hp", {214, 64, 72, 255}}};
        hud.abilities = abilities.get();
        hud.boss = [this] { return enemies->bossBar(); };
        engine.setHud(hud);
        obskur::MinimapDesc minimap;
        minimap.enabled = true;
        engine.setMinimap(minimap);
        obskur::log::info("demo_m13: the crypt is ready{}", autopilot ? ", autopilot on" : "");
        return true;
    }

    // A new map: a navigation grid for it (brains and the autopilot walk it).
    void mapChanged(Engine& engine) {
        const auto* tiled = engine.tiledMap();
        const auto* map = engine.terrain().map();
        if (tiled == nullptr || map == nullptr || tiled->path == gridFor) return;
        gridFor = tiled->path;
        grid = std::make_shared<const rpg::NavGrid>(rpg::NavGrid::build(*map, {}, rpg::NavAgent{}));
        brains->setGrid(grid);
        route.clear();
        routeGoal = glm::vec3(-1.0e9f);
        obskur::log::info("demo_m13: entered {} ({})", tiled->path, engine.mapInfo().displayName);
    }

    // Walk cycles from motion, the party leader's control, the fallen fading away.
    void looks(obskur::scene::SystemContext& ctx) {
        auto& reg = ctx.registry;
        constexpr std::uint64_t kStepsPerFrame = devart::kCharacterFrameMs * 60 / 1000;
        for (const auto [e, look, sprite, body] : reg.view<Look, Sprite, Body>().each()) {
            const glm::vec2 v = body.velocity;
            const glm::vec2 screen{v.x - v.y, (v.x + v.y) * 0.5f};
            const bool moving = screen.x * screen.x + screen.y * screen.y > 1.0f;
            if (moving) look.row = static_cast<int>(obskur::scene::facingFrom(screen));
            const int frame = moving ? static_cast<int>((ctx.step / kStepsPerFrame) % 4) : 0;
            sprite.image = frames[std::clamp(look.row, 0, 3)][frame];
            if (!sprite.flash)
                sprite.tint = reg.all_of<rpg::Dead>(e) ? glm::u8vec4{90, 70, 60, 255} : look.tint;
        }
        std::vector<entt::entity> gone;
        for (const auto [e, enemy] : reg.view<rpg::Enemy>().each()) {
            if (enemy.defeated && reg.all_of<rpg::Dead>(e)) gone.push_back(e);
        }
        if (ctx.step % 45 == 0) {
            for (const entt::entity e : gone) ctx.scene.destroyLater(e);
        }
    }

    // --- the autopilot ----------------------------------------------------------------------

    void fail(const std::string& why) {
        obskur::log::error("demo_m13: acceptance failed: {}", why);
        failed = true;
    }

    std::vector<entt::entity> liveEnemies(const entt::registry& reg) const {
        std::vector<entt::entity> out;
        for (const auto [e, enemy] : reg.view<rpg::Enemy>().each()) {
            if (!enemy.defeated && !reg.all_of<rpg::Dead>(e)) out.push_back(e);
        }
        return out;
    }

    // A world direction toward p along the navigation grid (straight when no path).
    glm::vec2 walkTo(glm::vec3 from, glm::vec3 p) {
        if (glm::length(glm::vec2(p - routeGoal)) > 8.0f || route.empty()) {
            routeGoal = p;
            route.clear();
            routeAt = 0;
            const auto a = grid ? grid->locate(from) : std::nullopt;
            const auto b = grid ? grid->locate(p) : std::nullopt;
            if (a && b) {
                if (const auto path = rpg::findPath(*grid, *a, *b)) {
                    route = rpg::smoothPath(*grid, path->cells);
                }
            }
            if (route.empty()) route = {p};
        }
        while (routeAt + 1 < route.size() && glm::length(glm::vec2(route[routeAt] - from)) < 4.0f) {
            ++routeAt;
        }
        const glm::vec2 d = glm::vec2(route[routeAt] - from);
        const float len = glm::length(d);
        return len > 0.5f ? d / len : glm::vec2(0.0f);
    }

    // The stick for a world direction (screen space, §4.1).
    static glm::vec2 stickFor(glm::vec2 world) {
        const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
        const float len = std::sqrt(s.x * s.x + s.y * s.y);
        return len > 0.0f ? s / len : s;
    }

    void pilot(Engine& engine) {
        auto& devices = engine.inputDevices();
        auto& reg = engine.scene().registry();
        devices.keyUp(kKeyJ);
        devices.keyUp(kKeyTab);
        glm::vec2 dir{0.0f};
        ++timer;
        const entt::entity lead = party->leader();
        const auto pos = [&](entt::entity e) {
            const auto& t = reg.get<Transform>(e);
            return glm::vec3{t.x, t.y, t.z};
        };
        const glm::vec3 at = pos(lead);
        const std::string map = engine.tiledMap() ? engine.tiledMap()->path : std::string();
        // Fights the nearest live enemy; false when none is left.
        const auto fight = [&]() {
            const auto alive = liveEnemies(reg);
            if (alive.empty()) return false;
            entt::entity target = alive.front();
            for (const entt::entity e : alive) {
                if (glm::length(pos(e) - at) < glm::length(pos(target) - at)) target = e;
            }
            const glm::vec3 p = pos(target);
            const glm::vec2 d{p.x - at.x, p.y - at.y};
            if (glm::length(d) > 14.0f || std::abs(p.z - at.z) > 8.0f) {
                dir = walkTo(at, p);
            } else {
                if (timer % 3 == 0) dir = glm::normalize(d) * 0.3f; // face it
                if (timer % 20 == 0) devices.keyDown(kKeyJ);
            }
            return true;
        };
        const auto heroHp = reg.get<rpg::Stats>(hero).block.current("hp");
        if (heroHp <= 0.0) {
            fail("the hero fell");
            return;
        }
        switch (stage) {
        case 0: // Switch the leader to Mira and back.
            if (timer == 30 || timer == 60) devices.keyDown(kKeyTab);
            if (timer == 45 &&
                (party->leader() != mira || *engine.scene().camera().target() != mira ||
                 !reg.all_of<rpg::PlayerController>(mira))) {
                fail("Tab did not hand control and the camera to Mira");
            }
            if (timer == 75) {
                if (party->leader() != hero || !reg.all_of<rpg::Follower>(mira)) {
                    fail("Tab did not hand control back to the hero");
                } else {
                    obskur::log::info("demo_m13: the leader switched to Mira and back");
                    stage = 1;
                    timer = 0;
                }
            }
            break;
        case 1: // Clear the upper hall.
            if (timer < 30 || fight()) {
                if (timer > 60 * 90) fail("the hall was not cleared in time");
                break;
            }
            obskur::log::info("demo_m13: the hall is clear ({} defeated)", defeated);
            stage = 2;
            timer = 0;
            break;
        case 2: // Down the stairs.
            if (map == kLower) {
                stage = 3;
                timer = 0;
                break;
            }
            dir = walkTo(at, cell(16.0f, 11.0f));
            if (timer > 60 * 30) fail("never reached the stairs down");
            break;
        case 3: // The Warden.
            if (timer == 1 && glm::length(pos(mira) - at) > 40.0f) fail("Mira did not come along");
            if (timer < 30 || fight()) {
                if (timer > 60 * 120) fail("the Warden still stands");
                break;
            }
            if (!bossPhase) fail("the Warden never entered its second phase");
            obskur::log::info("demo_m13: the Warden is defeated");
            stage = 4;
            timer = 0;
            break;
        case 4: // Back up.
            if (map == kUpper) {
                stage = 5;
                timer = 0;
                break;
            }
            dir = walkTo(at, cell(1.0f, 1.0f));
            if (timer > 60 * 30) fail("never reached the stairs up");
            break;
        case 5: // Nothing came back upstairs; down once more to check the vault.
            if (timer == 60 && !liveEnemies(reg).empty()) fail("enemies came back in the hall");
            if (timer < 60) break;
            if (map == kLower) {
                stage = 6;
                timer = 0;
                break;
            }
            dir = walkTo(at, cell(16.0f, 11.0f));
            if (timer > 60 * 30) fail("never reached the stairs down again");
            break;
        case 6:
            if (timer < 60) break;
            if (!liveEnemies(reg).empty()) {
                fail("the Warden came back");
            } else if (!reg.valid(mira) || glm::length(pos(mira) - at) > 40.0f) {
                fail("Mira was left behind");
            } else if (miraHits == 0) {
                fail("Mira never hit an enemy");
            } else {
                obskur::log::info(
                    "demo_m13: acceptance ok (switched leaders, cleared both floors, the crypt "
                    "stays cleared): {} defeated, Mira hit {} times, hero hp {:.0f}, last travel "
                    "{:.1f} ms",
                    defeated, miraHits, heroHp, engine.lastTravelMs());
            }
            done = true;
            break;
        default:
            break;
        }
        const glm::vec2 stick = stickFor(dir) * std::min(1.0f, glm::length(dir));
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }

    void step(Engine& engine) {
        mapChanged(engine);
        if (engine.uiStack().empty() && !engine.transitioning() &&
            engine.scene().input().pressed("switch")) {
            party->cycle();
        }
        if (autopilot && !done && !failed) pilot(engine);
        if (autopilot && (done || failed)) {
            engine.inputDevices().gamepadAxis(kPadLeftX, 0.0f);
            engine.inputDevices().gamepadAxis(kPadLeftY, 0.0f);
        }
        const std::uint64_t n = engine.scene().stepCount();
        if (n > 0 && n % 300 == 0) {
            const auto& reg = engine.scene().registry();
            obskur::log::info("demo_m13: step {} state hash {:016x} hp {:.0f} stage {}", n,
                              obskur::scene::stateHash(engine.scene()),
                              reg.get<rpg::Stats>(hero).block.current("hp"), stage);
        }
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    for (const std::string_view a : args) {
        if (a == "--autopilot") demo->autopilot = true;
    }
    return {
        .title = "ObskurEngine demo M13",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.06f, 0.05f, 0.09f, 1.0f},
        .assets = {.folders = {OBSKUR_DEMO_ASSETS}},
        .start =
            [demo](Engine& engine) {
                if (!demo->build(engine)) {
                    obskur::log::error("demo_m13: could not build the crypt");
                    return;
                }
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                demo->step(engine);
            },
    };
}
