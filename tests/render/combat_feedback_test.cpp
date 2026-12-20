#include "render_fixture.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/state_hash.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <ostream>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace obskur;

std::unique_ptr<Engine> makeArena() {
    auto engine = test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(engine->audio());
    REQUIRE_FALSE(engine->audio()->hasDevice());
    return engine;
}

struct Tick {
    std::string decision;
    std::string ability;
    rpg::AbilityPhase phase;
    double health;
    bool stopped;
    bool warning;
    std::uint64_t hash;
    bool operator==(const Tick&) const = default;
};

std::vector<Tick> fight(bool feedback) {
    auto engine = makeArena();
    auto options = engine->settings();
    options.impactSounds = options.vibration = feedback;
    options.flashIntensity = feedback ? 1.f : 0.f;
    options.reducedMotion = !feedback;
    engine->setSettings(options);
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    world::TileMapDesc desc;
    desc.size = {16, 16};
    world::TileMap map(desc);
    scene.setMap(map);
    auto grid = std::make_shared<const rpg::NavGrid>(rpg::NavGrid::build(map, {}, rpg::NavAgent{}));
    rpg::PerceptionSystem perception(scene, nullptr);
    rpg::AbilityDef quake;
    quake.id = "quake";
    quake.effects = "area";
    quake.areaRadius = 16;
    quake.areaOffset = 8;
    quake.startup = .1;
    quake.active = .05;
    quake.cooldown = 2;
    auto library = rpg::AbilityLibrary::build(std::span(&quake, 1), {});
    REQUIRE(library);
    rpg::AbilitySystem actions(
        scene, std::make_shared<const rpg::AbilityLibrary>(std::move(*library)), nullptr);
    rpg::BrainDef guard;
    guard.id = "guard";
    guard.calm = "idle";
    guard.abilities = "quake 1";
    guard.attackRange = 24;
    auto brains = rpg::BrainLibrary::build(std::span(&guard, 1));
    REQUIRE(brains);
    rpg::BrainSystem ai(scene, std::make_shared<const rpg::BrainLibrary>(std::move(*brains)), grid,
                        &actions);
    rpg::addSteering(scene);
    rpg::DamageRulesDef def;
    def.knockback = 0;
    auto rules = rpg::DamageRules::make(def);
    REQUIRE(rules);
    rpg::CombatSystem combat(scene, std::move(*rules));
    std::vector<rpg::StatDef> defs;
    for (const auto& [name, value] : {std::pair{"hp", 100}, std::pair{"attack", 10},
                                      std::pair{"crit", 1}, std::pair{"defence", 0}}) {
        auto& stat = defs.emplace_back();
        stat.id = name;
        stat.value = value;
        stat.resource = stat.deathAtZero = stat.id == "hp";
    }
    auto sheet = rpg::StatSheet::build(defs);
    REQUIRE(sheet);
    auto shared = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
    const auto caster = scene.spawn({72, 72, 0});
    const auto hero = scene.spawn({88, 72, 0});
    for (auto actor : {caster, hero}) {
        reg.emplace<physics::Body>(actor);
        reg.emplace<rpg::Stats>(actor, rpg::Stats{rpg::StatBlock(shared)});
    }
    reg.emplace<rpg::Faction>(caster, "monsters");
    reg.emplace<rpg::Faction>(hero, "player");
    reg.emplace<rpg::Perception>(caster).facing = {1, 0};
    auto& brain = reg.emplace<rpg::Brain>(caster);
    brain.def = "guard";
    auto& action = reg.emplace<rpg::Abilities>(caster);
    action.known = "quake";
    reg.emplace<rpg::Hurtbox>(hero);
    scene.follow(hero);
    REQUIRE(engine->step(0));
    const auto empty = engine->lastUi();
    const auto still = engine->cameraView().origin;
    bool shaken = false, warned = false, held = false;
    std::vector<Tick> ticks;
    for (int i = 0; i < 28; ++i) {
        REQUIRE(engine->step(1));
        const bool stop = reg.all_of<rpg::Hitstop>(hero);
        const bool warning = action.phase == rpg::AbilityPhase::Startup;
        const double hp = reg.get<rpg::Stats>(hero).block.current("hp");
        if (warning) {
            CHECK(brain.ability == "quake");
            CHECK_FALSE(engine->lastUi() == empty);
            CHECK(engine->audio()->voiceCount() == 1);
            CHECK(hp == 100);
        }
        shaken |= engine->cameraView().origin != still;
        warned |= warning;
        held |= stop;
        ticks.push_back(
            {brain.state, brain.ability, action.phase, hp, stop, warning, scene::stateHash(scene)});
    }
    CHECK(warned);
    CHECK(held);
    CHECK_FALSE(ticks.back().stopped);
    CHECK(ticks.back().health == 85);
    CHECK(shaken == feedback);
    // Device-free playback only advances when pulled. One warning and an
    // optional pair of impact voices (body and critical overtone).
    CHECK(engine->audio()->voiceCount() == (feedback ? 3u : 1u));
    std::vector<float> samples(8192);
    REQUIRE(engine->audio()->render(samples) > 0);
    CHECK(std::any_of(samples.begin(), samples.end(), [](float x) { return std::abs(x) > .001f; }));
    return ticks;
}

TEST_CASE("combat feedback leaves guardian decisions, damage and timing unchanged") {
    const auto full = fight(true);
    const auto reduced = fight(false);
    REQUIRE(full.size() == reduced.size());
    for (std::size_t i = 0; i < full.size(); ++i) {
        CAPTURE(i);
        CHECK(full[i] == reduced[i]);
    }
}

TEST_CASE("damage dealt and taken have separate readable marks without flash or vibration") {
    auto engine = makeArena();
    auto options = engine->settings();
    options.flashIntensity = 0;
    options.vibration = false;
    options.reducedMotion = true;
    engine->setSettings(options);
    auto& scene = engine->scene();
    const auto hero = scene.spawn({80, 80, 0});
    const auto enemy = scene.spawn({100, 60, 0});
    scene.follow(hero);
    const auto number = scene.spawn({80, 80, 20});
    auto& damage = scene.registry().emplace<rpg::DamageNumber>(number);
    damage.text = "8";
    damage.target = enemy;
    const auto pixels = [&](glm::u8vec4 ink) {
        const auto& image = engine->lastUi();
        int count = 0;
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
                if (image.at(x, y) == ink) ++count;
        return count;
    };
    constexpr glm::u8vec4 gold{255, 218, 125, 255}, coral{255, 125, 107, 255};
    REQUIRE(engine->step(1));
    CHECK(pixels(gold) == 0);
    damage.attacker = hero;
    REQUIRE(engine->step(1));
    CHECK(pixels(gold) == 12);
    CHECK(pixels(coral) == 0);
    damage.target = hero;
    damage.attacker = enemy;
    REQUIRE(engine->step(1));
    CHECK(pixels(coral) >= 3);
    CHECK(pixels(gold) == 0);
    damage.age = damage.life;
    REQUIRE(engine->step(1));
    CHECK(pixels(coral) == 0);
}

TEST_CASE("a simultaneous trade uses one injury cue and respects the impact switch") {
    auto engine = makeArena();
    auto& scene = engine->scene();
    const auto hero = scene.spawn();
    const auto enemy = scene.spawn();
    scene.follow(hero);
    const auto hurt = engine->assets().vfs().read("combat/hurt.wav");
    REQUIRE(hurt);
    CHECK(hurt != engine->assets().vfs().read("combat/impact.wav"));
    for (bool enabled : {false, true}) {
        auto settings = engine->settings();
        settings.impactSounds = enabled;
        engine->setSettings(settings);
        rpg::Damaged hit;
        hit.target = enemy;
        scene.events().enqueue(hit);
        hit.target = hero;
        scene.events().enqueue(hit);
        REQUIRE(engine->step(1));
        CHECK(engine->audio()->voiceCount() == (enabled ? 1u : 0u));
    }
}

TEST_CASE("combat cues coalesce, ignore cancelled attacks and survive scene replacement") {
    auto engine = makeArena();
    auto& world = engine->scene();
    auto& reg = world.registry();
    const auto attacker = world.spawn({});
    reg.emplace<rpg::Abilities>(attacker).phase = rpg::AbilityPhase::Startup;
    reg.emplace<rpg::AttackIntent>(attacker).area = true;
    reg.remove<rpg::AttackIntent>(attacker);
    REQUIRE(engine->step(1));
    CHECK(engine->audio()->voiceCount() == 0);
    auto& intent = reg.emplace<rpg::AttackIntent>(attacker);
    intent.melee = true;
    intent.projectile = true;
    reg.patch<rpg::AttackIntent>(attacker);
    REQUIRE(engine->step(4));
    CHECK(engine->audio()->voiceCount() == 2);
    reg.patch<rpg::AttackIntent>(attacker);
    world.destroyLater(attacker);
    world.events().enqueue(rpg::Damaged{});
    world.events().enqueue(rpg::Damaged{});
    REQUIRE(engine->step(1));
    CHECK(engine->audio()->voiceCount() == 3);
    auto next = std::make_unique<scene::Scene>();
    auto e = next->spawn({});
    next->registry().emplace<rpg::Abilities>(e).phase = rpg::AbilityPhase::Startup;
    next->registry().emplace<rpg::AttackIntent>(e).area = true;
    engine->setScene(std::move(next));
    REQUIRE(engine->step(2));
    CHECK(engine->audio()->voiceCount() == 4);
}

} // namespace

namespace {
struct VirtualPad {
    SDL_JoystickID id = 0;
    SDL_Gamepad* pad = nullptr;
    Uint16 low = 0;
    Uint16 high = 0;
    int pulses = 0;
    static bool SDLCALL receive(void* data, Uint16 low, Uint16 high) {
        auto& self = *static_cast<VirtualPad*>(data);
        self.low = low;
        self.high = high;
        if (low || high) ++self.pulses;
        return true;
    }
    ~VirtualPad() {
        if (pad) SDL_CloseGamepad(pad);
        if (id) SDL_DetachVirtualJoystick(id);
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
};
} // namespace

TEST_CASE("combat rumble follows focused damage and a deliberately used virtual controller") {
    using namespace obskur;
    auto engine = makeArena();
    REQUIRE(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
    VirtualPad device;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.userdata = &device;
    desc.Rumble = &VirtualPad::receive;
    device.id = SDL_AttachVirtualJoystick(&desc);
    REQUIRE(device.id != 0);
    device.pad = SDL_OpenGamepad(device.id);
    REQUIRE(device.pad);
    auto& world = engine->scene();
    const auto hero = world.spawn();
    const auto enemy = world.spawn();
    world.follow(hero);
    const auto hurt = [&](entt::entity victim, bool critical) {
        rpg::Damaged hit;
        hit.target = victim;
        hit.critical = critical;
        world.events().enqueue(hit);
        REQUIRE(engine->step(1));
    };
    SDL_Event input{};
    input.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    input.gbutton.which = device.id;
    engine->handleEvent(input);
    hurt(hero, true);
    CHECK(device.pulses == 0);
    auto settings = engine->settings();
    settings.vibration = true;
    engine->setSettings(settings);
    hurt(enemy, true);
    CHECK(device.pulses == 0);
    hurt(hero, false);
    REQUIRE(device.pulses == 1);
    const auto light = device.low;
    CHECK(light > 0);
    hurt(hero, true);
    CHECK(device.low > light);
    CHECK(device.high > 0);
    settings.vibration = false;
    engine->setSettings(settings);
    CHECK(device.low == 0);
    settings.vibration = true;
    engine->setSettings(settings);
    input.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    engine->handleEvent(input);
    input.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    input.gaxis.which = device.id;
    input.gaxis.value = 100;
    engine->handleEvent(input);
    hurt(hero, true);
    CHECK(device.pulses == 2);
    input.gaxis.value = -25000;
    engine->handleEvent(input);
    hurt(hero, true);
    CHECK(device.pulses == 3);
    input.type = SDL_EVENT_GAMEPAD_REMOVED;
    input.gdevice.which = device.id;
    engine->handleEvent(input);
    device.pad = nullptr; // removal closes the pad
    hurt(hero, true);
    CHECK(device.pulses == 3);
}
