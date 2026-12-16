// demo_m12 (roadmap M12.9): the M12 showcase, an arena on the multi-level terrain of demo_m2 and
// demo_m3. The hero has health, mana and four abilities: a slash (J, East), a bolt (L, left
// shoulder), a bomb thrown in an arc (U, right shoulder) and a dodge roll (K, North). Training
// dummies take damage, flash, show damage numbers, die and drop gold and potions; a chest holds a
// sword; I (or Back) opens the character screen to equip it. The stock HUD shows the bars and
// the ability bar.
//
//   demo_m12 [--autopilot] [--record FILE | --replay FILE]
//
// --autopilot plays the fight with the keyboard and a gamepad: it slashes the first dummy to
// death and collects its loot, kills the second with bolts, throws a bomb onto the dummy on the
// plateau, rolls, opens the chest, equips the sword through the character screen and logs
// "demo_m12: acceptance ok". --record writes the input of every fixed step to FILE when the
// autopilot is done; --replay plays it back. Both log the state hash (with the fighters'
// health) every 60 steps, so CI compares a recorded fight and its replay line by line.

#include <obskur/obskur.hpp>

#include "app/character_screen.hpp"
#include "app/engine.hpp"
#include "core/log.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/input/recording.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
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
#include <vector>

namespace {

using obskur::Engine;
using obskur::physics::Body;
using obskur::scene::Facing;
using obskur::scene::Sprite;
using obskur::scene::Transform;
namespace devart = obskur::devart;
namespace rpg = obskur::rpg;
using obskur::assets::Image;

// Keyboard scancodes and gamepad codes as SDL numbers them.
constexpr std::uint16_t kKeyE = 8;
constexpr std::uint16_t kKeyI = 12;
constexpr std::uint16_t kKeyJ = 13;
constexpr std::uint16_t kKeyK = 14;
constexpr std::uint16_t kKeyL = 15;
constexpr std::uint16_t kKeyU = 24;
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
constexpr std::uint16_t kPadSouth = 0;
constexpr std::uint16_t kPadEast = 1;
constexpr std::uint16_t kPadDown = 12;
constexpr std::uint16_t kPadRight = 14;

// The hero starts on the east–west path south of the plateau (level 1, whose south face runs
// along y = 288).
constexpr glm::vec3 kStart{360.0f, 368.0f, 0.0f};
// World directions of the screen's east and north (§4.1).
constexpr glm::vec2 kEast{0.70710678f, -0.70710678f};
constexpr glm::vec2 kNorth{-0.70710678f, -0.70710678f};

// The screen direction of a world direction on the ground: what the stick must point at.
glm::vec2 screenOf(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    return s / std::sqrt(s.x * s.x + s.y * s.y);
}

Image crop(const Image& sheet, glm::ivec2 pos, glm::ivec2 size) {
    Image out(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) out.set(x, y, sheet.at(pos.x + x, pos.y + y));
    }
    return out;
}

// A small filled shape with a darker outline: the demo's item, chest and projectile art.
Image blob(glm::ivec2 size, glm::u8vec4 fill, bool round) {
    Image out(size.x, size.y);
    const glm::vec2 c = glm::vec2(size) * 0.5f;
    const glm::u8vec4 edge{static_cast<std::uint8_t>(fill.r / 2),
                           static_cast<std::uint8_t>(fill.g / 2),
                           static_cast<std::uint8_t>(fill.b / 2), 255};
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const glm::vec2 d = (glm::vec2(x, y) + 0.5f - c) / c;
            const float r = round ? d.x * d.x + d.y * d.y : std::max(std::abs(d.x), std::abs(d.y));
            if (r > 1.0f) continue;
            out.set(x, y, r > 0.55f ? edge : fill);
        }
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

rpg::AbilityDef ability(std::string id, std::string effects, double cooldown) {
    rpg::AbilityDef d;
    d.id = std::move(id);
    d.effects = std::move(effects);
    d.cooldown = cooldown;
    d.startup = 0.05;
    d.active = 0.05;
    d.recovery = 0.15;
    return d;
}

struct Demo {
    bool autopilot = false;
    std::string recordPath;
    std::string replayPath;

    entt::entity hero = entt::null;
    entt::entity chest = entt::null;
    std::vector<entt::entity> dummies;
    std::vector<bool> looted;
    std::vector<int> deadFor;

    std::shared_ptr<const rpg::ItemLibrary> items;
    std::shared_ptr<const rpg::AbilityLibrary> abilities;
    std::unique_ptr<rpg::ItemSystems> itemSystems;
    std::unique_ptr<rpg::HitboxSystem> hitboxes;
    std::unique_ptr<rpg::CombatSystem> combat;
    std::unique_ptr<rpg::AbilitySystem> abilitySystem;

    std::uint32_t heroFrames[4][4]{};
    std::uint32_t dummyImage = 0, coinImage = 0, potionImage = 0, swordImage = 0;
    std::uint32_t boltImage = 0, bombImage = 0, chestImage = 0;

    // Autopilot state.
    int stage = 0;
    int timer = 0;
    int steps = 0;
    bool failed = false;
    bool done = false;
    int damaged = 0;
    int crits = 0;
    bool rolled = false;
    bool bombLanded = false;
    bool sawNumbers = false;

    void onDamaged(const rpg::Damaged& d) {
        ++damaged;
        if (d.critical) ++crits;
    }
    void onLanded(const rpg::ProjectileLanded& l) {
        if (l.def == "bomb") {
            bombLanded = true;
            obskur::log::info("demo_m12: the bomb landed at ({:.1f}, {:.1f}, {:.1f})", l.position.x,
                              l.position.y, l.position.z);
        }
    }

    bool build(Engine& engine) {
        const std::optional<demo::Art> art = demo::loadArt(engine);
        if (!art) return false;
        engine.setTerrain(demo::buildMap(), demo::style(), art->tiles);
        const devart::Output sheets = devart::generate(devart::kDefaultSeed);
        for (int dir = 0; dir < 4; ++dir) {
            for (int frame = 0; frame < 4; ++frame) {
                heroFrames[dir][frame] = engine.addSpriteImage(
                    std::format("demo_m12/hero_{}_{}", dir, frame),
                    crop(sheets.character,
                         {frame * devart::kCharacterFrame.x, dir * devart::kCharacterFrame.y},
                         devart::kCharacterFrame));
            }
        }
        dummyImage = engine.addSpriteImage("demo_m12/dummy",
                                           crop(sheets.character, {0, 0}, devart::kCharacterFrame));
        coinImage = engine.addSpriteImage("demo_m12/coin", blob({5, 5}, {250, 210, 80, 255}, true));
        potionImage =
            engine.addSpriteImage("demo_m12/potion", blob({5, 7}, {220, 70, 90, 255}, true));
        swordImage =
            engine.addSpriteImage("demo_m12/sword", blob({3, 9}, {200, 205, 220, 255}, false));
        boltImage =
            engine.addSpriteImage("demo_m12/bolt", blob({5, 5}, {140, 220, 255, 255}, true));
        bombImage = engine.addSpriteImage("demo_m12/bomb", blob({6, 6}, {70, 70, 90, 255}, true));
        chestImage =
            engine.addSpriteImage("demo_m12/chest", blob({14, 10}, {150, 100, 50, 255}, false));

        // Input: the engine's bindings plus the bolt, bomb and character screen.
        obskur::input::Bindings bindings = engine.bindings();
        const auto extra = obskur::input::Bindings::fromJson(R"({
          "actions": {
            "bolt":      ["key:L", "pad:LeftShoulder"],
            "bomb":      ["key:U", "pad:RightShoulder"],
            "character": ["key:I", "pad:Back"]
          },
          "axes": {}
        })");
        if (extra) {
            for (const auto& a : extra->actions) bindings.actions.push_back(a);
        }
        engine.setBindings(bindings);

        // Rules: stats, damage, factions, items, loot and abilities.
        const std::vector<rpg::StatDef> stats{stat("hp", 60.0, true, true), stat("mp", 40.0, true),
                                              stat("attack", 12.0), stat("defence", 1.0),
                                              stat("crit", 0.1)};
        auto sheet = rpg::StatSheet::build(stats);
        if (!sheet) return false;
        const auto statSheet = std::make_shared<const rpg::StatSheet>(std::move(*sheet));

        std::vector<rpg::ItemDef> itemDefs(4);
        itemDefs[0].id = "gold";
        itemDefs[0].name = "Gold";
        itemDefs[0].category = "currency";
        itemDefs[1].id = "potion";
        itemDefs[1].name = "Potion";
        itemDefs[1].category = "consumable";
        itemDefs[1].use = "heal hp 25";
        itemDefs[2].id = "sword";
        itemDefs[2].name = "Sword";
        itemDefs[2].category = "equipment";
        itemDefs[2].stackSize = 1;
        itemDefs[2].slot = "weapon";
        itemDefs[2].modifiers = "attack +8";
        itemDefs[3].id = "bread";
        itemDefs[3].name = "Bread";
        itemDefs[3].category = "consumable";
        itemDefs[3].use = "heal hp 5";
        std::vector<rpg::LootTableDef> loot(1);
        loot[0].id = "dummy";
        loot[0].guaranteed = "gold x5-10";
        loot[0].entries = "potion w1, bread w1";
        std::vector<std::string> errors;
        auto itemLib = rpg::ItemLibrary::build(itemDefs, loot, statSheet.get(), nullptr, &errors);
        if (!itemLib) {
            obskur::log::error("demo_m12: items: {}", errors.empty() ? "?" : errors.front());
            return false;
        }
        items = std::make_shared<const rpg::ItemLibrary>(std::move(*itemLib));

        std::vector<rpg::AbilityDef> abilityDefs;
        abilityDefs.push_back(ability("slash", "area", 0.35));
        abilityDefs.back().areaRadius = 12.0;
        abilityDefs.back().areaOffset = 12.0;
        abilityDefs.push_back(ability("bolt", "projectile", 0.8));
        abilityDefs.back().cost = "mp 5";
        abilityDefs.back().projectile = "bolt";
        abilityDefs.back().power = 80.0;
        abilityDefs.back().element = "arcane";
        abilityDefs.push_back(ability("bomb", "projectile", 2.0));
        abilityDefs.back().cost = "mp 10";
        abilityDefs.back().projectile = "bomb";
        abilityDefs.back().range = 40.0;
        abilityDefs.back().element = "fire";
        abilityDefs.push_back(ability("roll", "dash", 0.6));
        abilityDefs.back().startup = 0.0;
        abilityDefs.back().iframes = 0.3;
        abilityDefs.back().dashTime = 0.18;
        std::vector<rpg::ProjectileDef> shots(2);
        shots[0].id = "bolt";
        shots[0].prefab = "bolt";
        shots[0].speed = 180.0;
        shots[0].power = 80.0;
        shots[0].element = "arcane";
        shots[1].id = "bomb";
        shots[1].prefab = "bomb";
        shots[1].speed = 70.0;
        shots[1].gravity = 360.0;
        shots[1].arc = true;
        shots[1].areaRadius = 14.0;
        shots[1].power = 150.0;
        shots[1].element = "fire";
        auto abilityLib = rpg::AbilityLibrary::build(abilityDefs, shots, &errors, statSheet.get());
        if (!abilityLib) {
            obskur::log::error("demo_m12: abilities: {}", errors.empty() ? "?" : errors.front());
            return false;
        }
        abilities = std::make_shared<const rpg::AbilityLibrary>(std::move(*abilityLib));

        std::vector<rpg::FactionDef> factionDefs(2);
        factionDefs[0].id = "player";
        factionDefs[1].id = "dummies";
        auto factionTable = rpg::FactionTable::build(factionDefs);
        if (!factionTable) return false;
        const auto factions = std::make_shared<const rpg::FactionTable>(std::move(*factionTable));
        auto rules = rpg::DamageRules::make({});
        if (!rules) return false;

        // Systems, in their Gameplay order: statuses, stats (Died), the controller, abilities,
        // items, combat; hitboxes run in the Combat phase.
        obskur::scene::Scene& scene = engine.scene();
        rpg::addStatusSystems(scene);
        rpg::addStatSystems(scene);
        rpg::addPlayerController(scene);
        abilitySystem = std::make_unique<rpg::AbilitySystem>(scene, abilities, factions);
        abilitySystem->spawnPrefab = [this, &engine](std::string_view prefab, glm::vec3 at) {
            const entt::entity e = engine.scene().spawn(at);
            auto& s = engine.scene().registry().emplace<Sprite>(e);
            s.image = prefab == "bomb" ? bombImage : boltImage;
            s.pivot = prefab == "bomb" ? glm::ivec2{3, 5} : glm::ivec2{2, 4};
            if (prefab == "bolt") s.emissiveStrength = 1.0f;
            return e;
        };
        itemSystems = std::make_unique<rpg::ItemSystems>(scene, items);
        combat = std::make_unique<rpg::CombatSystem>(scene, std::move(*rules));
        hitboxes = std::make_unique<rpg::HitboxSystem>(scene, factions);
        scene.events().sink<rpg::Damaged>().connect<&Demo::onDamaged>(*this);
        scene.events().sink<rpg::ProjectileLanded>().connect<&Demo::onLanded>(*this);
        scene.systems().add(obskur::scene::Phase::Animation, "demo_m12 looks",
                            [this](obskur::scene::SystemContext& ctx) { looks(ctx); });

        // The hero.
        auto& reg = scene.registry();
        hero = scene.spawn(kStart);
        Body heroBody;
        heroBody.radius = 4.0f;
        heroBody.height = 24.0f;
        reg.emplace<Body>(hero, heroBody);
        auto& controller = reg.emplace<rpg::PlayerController>(hero);
        controller.facing = Facing::East;
        reg.emplace<Sprite>(
            hero, Sprite{.image = heroFrames[2][0],
                         .pivot = {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1}});
        reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(statSheet)});
        reg.emplace<rpg::Faction>(hero, rpg::Faction{"player"});
        auto& hurt = reg.emplace<rpg::Hurtbox>(hero);
        hurt.iframes = 0.5f;
        reg.emplace<rpg::Attacker>(hero);
        reg.emplace<rpg::Inventory>(hero, rpg::Inventory(9));
        reg.emplace<rpg::Equipment>(hero);
        auto& known = reg.emplace<rpg::Abilities>(hero);
        known.known = "slash bolt bomb roll";
        known.bindings = "attack slash, bolt bolt, bomb bomb, dodge roll";
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});

        // Training dummies: one by the path, one further east, one on the plateau.
        const glm::vec3 spots[] = {
            {kStart.x + kEast.x * 26.0f, kStart.y + kEast.y * 26.0f, 0.0f},
            {kStart.x + kEast.x * 90.0f, kStart.y + kEast.y * 90.0f, 0.0f},
            {kStart.x + kNorth.x * 124.0f, kStart.y + kNorth.y * 124.0f, 16.0f},
        };
        for (const glm::vec3& at : spots) {
            const entt::entity d = scene.spawn(at);
            Body b;
            b.radius = 5.0f;
            b.height = 22.0f;
            reg.emplace<Body>(d, b);
            reg.emplace<Sprite>(
                d, Sprite{.image = dummyImage,
                          .pivot = {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1},
                          .tint = {200, 150, 100, 255}});
            auto& st = reg.emplace<rpg::Stats>(d, rpg::Stats{rpg::StatBlock(statSheet)});
            st.block.setBase("hp", 30.0);
            st.block.setCurrent("hp", 30.0);
            st.block.setBase("crit", 0.0);
            reg.emplace<rpg::Faction>(d, rpg::Faction{"dummies"});
            reg.emplace<rpg::Hurtbox>(d);
            reg.emplace<rpg::Poise>(d);
            dummies.push_back(d);
            looted.push_back(false);
            deadFor.push_back(0);
        }

        // The chest, south-west of the start, with the sword.
        chest = scene.spawn({kStart.x - 40.0f, kStart.y + 8.0f, 0.0f});
        reg.emplace<Sprite>(chest, Sprite{.image = chestImage, .pivot = {7, 9}});
        reg.emplace<rpg::Chest>(chest).items = "sword";
        auto& interact = reg.emplace<rpg::Interactable>(chest);
        interact.kind = "chest";
        interact.prompt = "@interact.use";

        obskur::HudDesc hudDesc;
        hudDesc.enabled = true;
        hudDesc.abilities = abilities.get();
        engine.setHud(hudDesc);

        if (!replayPath.empty()) {
            std::string error;
            auto recording = obskur::input::InputRecording::load(replayPath, &error);
            if (!recording) {
                obskur::log::error("demo_m12: cannot replay {}: {}", replayPath, error);
            } else {
                obskur::log::info("demo_m12: replaying {} steps from {}", recording->size(),
                                  replayPath);
                engine.playRecording(std::move(*recording));
                autopilot = false;
            }
        }
        if (!recordPath.empty()) engine.startRecording();
        obskur::log::info("demo_m12: arena ready, {} dummies{}", dummies.size(),
                          autopilot ? ", autopilot on" : "");
        return true;
    }

    // Walk frames for the hero, art for pickups, dead dummies tipping over and dropping loot.
    void looks(obskur::scene::SystemContext& ctx) {
        auto& reg = ctx.registry;
        constexpr std::uint64_t kStepsPerFrame = devart::kCharacterFrameMs * 60 / 1000;
        if (reg.valid(hero)) {
            const auto& c = reg.get<rpg::PlayerController>(hero);
            const auto& body = reg.get<Body>(hero);
            const int row = static_cast<int>(c.facing);
            const int frame =
                c.moving && body.onGround ? static_cast<int>((ctx.step / kStepsPerFrame) % 4) : 0;
            reg.get<Sprite>(hero).image = heroFrames[row][frame];
        }
        for (const auto [e, p] : reg.view<rpg::Pickup>().each()) {
            if (reg.all_of<Sprite>(e)) continue;
            Sprite s;
            s.image = p.item == "gold" ? coinImage : p.item == "sword" ? swordImage : potionImage;
            s.pivot = p.item == "sword" ? glm::ivec2{1, 8} : glm::ivec2{2, 4};
            reg.emplace<Sprite>(e, s);
        }
        for (std::size_t i = 0; i < dummies.size(); ++i) {
            const entt::entity d = dummies[i];
            if (!reg.valid(d) || !reg.all_of<rpg::Dead>(d)) continue;
            if (!looted[i]) {
                looted[i] = true;
                const auto& t = reg.get<Transform>(d);
                for (const rpg::ItemStack& s : items->roll("dummy", ctx.rng)) {
                    rpg::spawnPickup(ctx.scene, {t.x, t.y, t.z}, s, ctx.rng);
                }
                obskur::log::info("demo_m12: dummy {} down at step {}", i + 1, ctx.step);
            }
            auto& sprite = reg.get<Sprite>(d);
            if (!sprite.flash) sprite.tint = {90, 70, 60, 255};
            if (++deadFor[i] == 90) ctx.scene.destroyLater(d);
        }
        if (reg.valid(chest) && reg.get<rpg::Chest>(chest).opened) {
            reg.get<Sprite>(chest).tint = {120, 110, 100, 255};
            reg.get<rpg::Interactable>(chest).enabled = false;
        }
    }

    // --- the autopilot ----------------------------------------------------------------------

    void fail(const std::string& why) {
        obskur::log::error("demo_m12: acceptance failed: {}", why);
        failed = true;
    }

    bool dead(std::size_t i, const entt::registry& reg) const {
        return !reg.valid(dummies[i]) || reg.all_of<rpg::Dead>(dummies[i]);
    }

    // Sets the controls for the next step.
    void pilot(Engine& engine) {
        auto& devices = engine.inputDevices();
        auto& reg = engine.scene().registry();
        for (const std::uint16_t key : {kKeyE, kKeyI, kKeyJ, kKeyK, kKeyL, kKeyU}) {
            devices.keyUp(key);
        }
        for (const std::uint16_t b : {kPadSouth, kPadEast, kPadDown, kPadRight}) {
            devices.gamepadButton(b, false);
        }
        glm::vec2 dir{0.0f, 0.0f};
        const Transform& t = reg.get<Transform>(hero);
        const glm::vec2 at{t.x, t.y};
        const auto toward = [&](glm::vec3 p, float within) {
            const glm::vec2 d{p.x - at.x, p.y - at.y};
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            if (len <= within) return true;
            dir = d / len;
            return false;
        };
        const auto pos = [&](entt::entity e) {
            const auto& x = reg.get<Transform>(e);
            return glm::vec3{x.x, x.y, x.z};
        };
        const auto tap = [&](std::uint16_t key, int every) {
            if (timer % every == 0) devices.keyDown(key);
        };
        const auto face = [&](glm::vec2 world) { dir = world * 0.3f; }; // turns, barely moving
        ++timer;
        auto* inventory = reg.try_get<rpg::Inventory>(hero);
        switch (stage) {
        case 0: // Slash the first dummy to death.
            if (dead(0, reg)) {
                obskur::log::info("demo_m12: slashed the first dummy down ({} hits so far)",
                                  damaged);
                stage = 1;
                timer = 0;
                break;
            }
            if (!toward(pos(dummies[0]), 18.0f)) break;
            if (timer % 2 == 0) face(kEast);
            tap(kKeyJ, 24);
            if (timer > 1200) fail("the first dummy never fell");
            break;
        case 1: { // Collect its loot: walk to the nearest pickup until none is left.
            entt::entity nearest = entt::null;
            float best = 1.0e9f;
            for (const auto [e, p, pt] : reg.view<rpg::Pickup, Transform>().each()) {
                const float d = std::hypot(pt.x - at.x, pt.y - at.y);
                if (d < best) {
                    best = d;
                    nearest = e;
                }
            }
            if (nearest != entt::null) {
                toward(pos(nearest), 4.0f);
            } else if (inventory->purse().contains("gold") && timer > 30) {
                obskur::log::info("demo_m12: collected {} gold", inventory->purse().at("gold"));
                stage = 2;
                timer = 0;
                break;
            }
            if (timer > 600) fail("never collected the dummy's gold");
            break;
        }
        case 2: { // Bolts at the second dummy, from 50 units screen-west of it.
            if (dead(1, reg)) {
                obskur::log::info("demo_m12: bolted the second dummy down");
                stage = 3;
                timer = 0;
                break;
            }
            const glm::vec3 target = pos(dummies[1]);
            const glm::vec2 spot = glm::vec2(target) - kEast * 50.0f;
            if (timer < 1000 && !toward({spot, 0.0f}, 2.0f)) break;
            if (timer < 1000) timer = 1000; // arrived
            if (timer < 1010) {
                face(kEast);
                break;
            }
            tap(kKeyL, 50);
            if (timer > 2500) fail("the bolts never brought the second dummy down");
            break;
        }
        case 3: { // Walk north under the plateau and throw a bomb onto its dummy.
            const glm::vec3 target = pos(dummies[2]);
            const glm::vec2 throwFrom = glm::vec2(target) - kNorth * 40.0f;
            if (timer < 1000 && !toward({throwFrom, 0.0f}, 3.0f)) break;
            if (timer < 1000) timer = 1000; // arrived
            if (timer < 1010) {
                face(kNorth);
                break;
            }
            tap(kKeyU, 150);
            if (dead(2, reg)) {
                obskur::log::info("demo_m12: the bomb took the plateau's dummy down");
                stage = 4;
                timer = 0;
            } else if (timer > 2600) {
                fail("the bombs never took the plateau's dummy down");
            }
            break;
        }
        case 4: // Roll.
            if (timer == 2) devices.keyDown(kKeyK);
            if (timer > 3 && reg.all_of<rpg::Invulnerable>(hero)) rolled = true;
            if (timer > 40) {
                if (!rolled) fail("the roll gave no invulnerability");
                stage = 5;
                timer = 0;
            }
            break;
        case 5: { // Open the chest.
            const glm::vec3 c = pos(chest);
            if (reg.get<rpg::Chest>(chest).opened) {
                obskur::log::info("demo_m12: opened the chest");
                stage = 6;
                timer = 0;
                break;
            }
            if (!toward(c, 12.0f)) break;
            if (timer % 2 == 0) face(glm::normalize(glm::vec2(c.x - at.x, c.y - at.y)));
            tap(kKeyE, 20);
            if (timer > 900) fail("never opened the chest");
            break;
        }
        case 6: { // The character screen: move to the sword's slot and equip it.
            const auto& slots = inventory->slots();
            int sword = -1;
            for (std::size_t i = 0; i < slots.size(); ++i) {
                if (slots[i].item == "sword") sword = static_cast<int>(i);
            }
            if (timer == 2) {
                if (sword < 0) {
                    fail("the sword is not in the inventory");
                    break;
                }
                obskur::log::info("demo_m12: the sword is in slot {}", sword + 1);
                swordSlot = sword;
                devices.keyDown(kKeyI);
                break;
            }
            // From slot 1: right (slot % 3) times, down (slot / 3) times, one press each 8 steps.
            const int rights = swordSlot % 3;
            const int downs = swordSlot / 3;
            const int n = (timer - 10) / 8;
            const bool press = timer >= 10 && (timer - 10) % 8 == 0;
            if (press && n < rights) devices.gamepadButton(kPadRight, true);
            if (press && n >= rights && n < rights + downs) devices.gamepadButton(kPadDown, true);
            if (press && n == rights + downs) devices.gamepadButton(kPadSouth, true);
            if (press && n == rights + downs + 2) devices.gamepadButton(kPadEast, true);
            if (n > rights + downs + 4) {
                stage = 7;
                timer = 0;
            }
            break;
        }
        case 7: { // Check the result.
            const auto& eq = reg.get<rpg::Equipment>(hero);
            const double attack = reg.get<rpg::Stats>(hero).block.get("attack");
            if (eq.item("weapon") != "sword") {
                fail("the sword is not equipped");
            } else if (attack != 20.0) {
                fail(std::format("attack is {} with the sword, not 20", attack));
            } else if (!engine.uiStack().empty()) {
                fail("the character screen is still open");
            } else if (!bombLanded || !sawNumbers) {
                fail("no bomb landed or no damage numbers were seen");
            } else {
                obskur::log::info(
                    "demo_m12: acceptance ok (fought, looted, equipped): {} hits, {} critical, "
                    "{} gold, attack {}, hp {}/{}",
                    damaged, crits, inventory->purse().at("gold"), attack,
                    reg.get<rpg::Stats>(hero).block.current("hp"),
                    reg.get<rpg::Stats>(hero).block.get("hp"));
            }
            done = true;
            break;
        }
        default:
            break;
        }
        const glm::vec2 stick =
            (dir.x == 0.0f && dir.y == 0.0f)
                ? dir
                : screenOf(dir) * std::min(1.0f, std::sqrt(dir.x * dir.x + dir.y * dir.y));
        devices.gamepadAxis(kPadLeftX, stick.x);
        devices.gamepadAxis(kPadLeftY, stick.y);
    }
    int swordSlot = 0;

    void saveRecording(Engine& engine) {
        if (!engine.recording()) return;
        const obskur::input::InputRecording r = engine.stopRecording();
        if (r.save(recordPath)) {
            obskur::log::info("demo_m12: recorded {} steps to {}", r.size(), recordPath);
        } else {
            obskur::log::error("demo_m12: cannot write {}", recordPath);
        }
    }

    // The character screen opens on the character action (in play, a replay too).
    void screens(Engine& engine) {
        if (engine.uiStack().empty() && !engine.transitioning() &&
            engine.scene().input().pressed("character")) {
            obskur::CharacterScreenDesc desc;
            desc.actor = hero;
            desc.items = items;
            desc.abilities = abilities;
            obskur::pushCharacterScreen(engine, std::move(desc));
        }
    }

    void step(Engine& engine) {
        ++steps;
        screens(engine);
        const auto& reg = engine.scene().registry();
        if (!reg.view<rpg::DamageNumber>().empty()) sawNumbers = true;
        if (autopilot && !done && !failed) pilot(engine);
        if (autopilot && (done || failed)) {
            saveRecording(engine);
            auto& devices = engine.inputDevices();
            devices.gamepadAxis(kPadLeftX, 0.0f);
            devices.gamepadAxis(kPadLeftY, 0.0f);
        }
        const std::uint64_t n = engine.scene().stepCount();
        if (n > 0 && n % 60 == 0) {
            std::string fighters;
            for (const entt::entity e : dummies) {
                fighters += reg.valid(e)
                                ? std::format(" {:.0f}", reg.get<rpg::Stats>(e).block.current("hp"))
                                : std::string(" -");
            }
            obskur::log::info("demo_m12: step {} state hash {:016x} hp {:.0f} mp {:.0f} dummies{}",
                              n, obskur::scene::stateHash(engine.scene()),
                              reg.get<rpg::Stats>(hero).block.current("hp"),
                              reg.get<rpg::Stats>(hero).block.current("mp"), fighters);
        }
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--record" && i + 1 < args.size()) demo->recordPath = args[++i];
        if (a == "--replay" && i + 1 < args.size()) demo->replayPath = args[++i];
    }
    return {
        .title = "ObskurEngine demo M12",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
        .assets = {.folders = {OBSKUR_DEMO_ASSETS}},
        .start =
            [demo](Engine& engine) {
                if (!demo->build(engine)) {
                    obskur::log::error("demo_m12: could not build the arena");
                    return;
                }
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                demo->step(engine);
            },
    };
}
