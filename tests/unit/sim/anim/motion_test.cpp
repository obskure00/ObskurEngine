#include "core/loop.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/anim/graph.hpp"
#include "sim/input/recording.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <limits>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::anim;
constexpr float dt = 1.f / 60.f;

struct Art {
    assets::AssetManager assets{{.workers = 0}};
    assets::Handle<SpriteSheet> sheet;
    Art() {
        REQUIRE(assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) /
                                   "tests/fixtures/aseprite"));
        sheet = assets.loadNow<SpriteSheet>("hero.json");
        REQUIRE(sheet.ready());
    }
};

input::InputRecording record() {
    auto bindings = input::defaultBindings();
    input::Input deviceInput(bindings);
    input::Devices devices;
    input::InputRecording tape(bindings);
    for (int i = 0; i < 60; ++i) {
        devices.mouseButton(1, i == 0);
        deviceInput.latch(devices);
        tape.append(deviceInput.capture(tape.actionNames(), tape.axisNames()));
    }
    return tape;
}

struct Trace {
    std::vector<glm::vec2> path;
    std::vector<double> mana;
    std::vector<double> hp;
    std::vector<int> swings;
    std::vector<std::pair<int, std::string>> cues;
    std::vector<std::pair<int, int>> damage;
    bool operator==(const Trace&) const = default;
};

Trace replay(const input::InputRecording& tape, int hz, bool wall, double mana = 20) {
    Art art;
    scene::Scene level;
    level.setAssets(&art.assets);
    level.setMap(world::TileMap({.size = {16, 16}}));
    auto& reg = level.registry();
    auto hero = level.spawn({64, 96, 0});
    auto foe = level.spawn({84, 76, 0});
    physics::Body body;
    body.radius = 1;
    reg.emplace<physics::Body>(hero, body);
    reg.emplace<physics::Body>(foe, body);
    if (wall) {
        body.dynamic = false;
        body.shape = physics::FootprintShape::Box;
        body.halfExtents = {1, 32};
        reg.emplace<physics::Body>(level.spawn({72, 90, 0}), body);
    }
    reg.emplace<scene::Sprite>(hero);
    auto& a = reg.emplace<Animator>(hero);
    a.sheet = art.sheet.id();
    a.direction = Direction::E;
    std::string error;
    auto player = GraphPlayer::create(*art.sheet,
                                      {{"ready", "idle"},
                                       {"lunge",
                                        "idle",
                                        Direction::S,
                                        {{0, "footstep", 4.f},
                                         {0, "hitbox:on"},
                                         {1, "sound:blade", 4.f},
                                         {2, "hitbox:off", 4.f},
                                         {3, "", 4.f},
                                         {4, "", 4.f},
                                         {5, "cast:pulse"},
                                         {6, "cast:pulse"},
                                         {7, "cast:missing"},
                                         {44, "cast:busy"}}}},
                                      {{"ready", "lunge", "attack", 0, 2, 4}}, error);
    REQUIRE_MESSAGE(player.has_value(), error);
    auto& graph = reg.emplace<GraphPlayer>(hero, *player);
    rpg::StatDef mp;
    mp.id = "mp";
    mp.resource = true;
    mp.value = mana;
    auto hp = mp;
    hp.id = "hp";
    hp.value = 40;
    rpg::StatDef attack;
    attack.id = "attack";
    attack.value = 7;
    auto stats = rpg::StatSheet::build(std::vector<rpg::StatDef>{mp, hp, attack});
    REQUIRE(stats);
    auto shared = std::make_shared<const rpg::StatSheet>(std::move(*stats));
    for (auto e : {hero, foe}) reg.emplace<rpg::Stats>(e, rpg::Stats{rpg::StatBlock(shared)});
    reg.emplace<rpg::Hurtbox>(foe);
    reg.emplace<rpg::Attacker>(hero);
    reg.emplace<rpg::Abilities>(hero).known = "pulse busy";
    rpg::AbilityDef pulse;
    pulse.id = "pulse";
    pulse.effects = "area";
    pulse.areaRadius = 10;
    pulse.startup = 0;
    pulse.cost = "mp 3";
    auto busy = pulse;
    busy.id = "busy";
    busy.clip = "idle";
    auto book = rpg::AbilityLibrary::build(std::vector<rpg::AbilityDef>{pulse, busy}, {});
    REQUIRE(book);
    rpg::AbilitySystem abilities(
        level, std::make_shared<const rpg::AbilityLibrary>(std::move(*book)), nullptr);
    // Isolate authored timestamps from the optional hitstop effect tested separately.
    rpg::DamageRulesDef damage;
    damage.hitstop = 0;
    auto rules = rpg::DamageRules::make(damage);
    REQUIRE(rules);
    rpg::CombatSystem combat(level, std::move(*rules));
    rpg::HitboxSystem hitboxes(level, nullptr);
    Trace trace;
    struct Sink {
        Trace& t;
        int tick = 0;
        void cue(const AnimationEvent& e) { t.cues.emplace_back(tick, e.name); }
        void damage(const rpg::Damaged& d) { t.damage.emplace_back(tick, d.amount); }
    } sink{trace};
    level.events().sink<AnimationEvent>().connect<&Sink::cue>(sink);
    level.events().sink<rpg::Damaged>().connect<&Sink::damage>(sink);
    ManualClock clock;
    Loop loop(clock);
    for (int frame = 1; frame <= hz; ++frame) {
        clock.setNs(1000000000ULL * static_cast<std::uint64_t>(frame) /
                    static_cast<std::uint64_t>(hz));
        loop.tick([&](double fixed) {
            const auto tick = trace.path.size();
            REQUIRE(tick < tape.size());
            sink.tick = static_cast<int>(tick);
            level.input().replay(tape.actionNames(), tape.axisNames(), tape.frame(tick));
            if (level.input().pressed("attack")) REQUIRE(graph.buffer("attack", 3));
            level.step(static_cast<float>(fixed));
            const auto& t = reg.get<scene::Transform>(hero);
            trace.path.emplace_back(t.x, t.y);
            trace.hp.push_back(reg.get<rpg::Stats>(foe).block.current("hp"));
            trace.mana.push_back(reg.get<rpg::Stats>(hero).block.current("mp"));
            if (reg.get<rpg::Attacker>(hero).swinging) trace.swings.push_back(sink.tick);
        });
    }
    CHECK(trace.path.size() == tape.size());
    level.events().sink<AnimationEvent>().disconnect<&Sink::cue>(sink);
    level.events().sink<rpg::Damaged>().disconnect<&Sink::damage>(sink);
    return trace;
}

TEST_CASE(
    "motion: the same recorded attack at 30, 60 and 144 Hz has identical fixed-step outcomes") {
    const auto tape = record();
    for (bool wall : {false, true}) {
        CAPTURE(wall);
        const auto trace = replay(tape, 60, wall);
        CHECK(trace == replay(tape, 30, wall));
        CHECK(trace == replay(tape, 144, wall));
        REQUIRE(trace.path.size() == 60);
        CHECK(trace.cues == std::vector<std::pair<int, std::string>>{{2, "footstep"},
                                                                     {2, "hitbox:on"},
                                                                     {3, "sound:blade"},
                                                                     {4, "hitbox:off"},
                                                                     {7, "cast:pulse"},
                                                                     {8, "cast:pulse"},
                                                                     {9, "cast:missing"},
                                                                     {46, "cast:busy"}});
        CHECK(trace.swings == std::vector<int>{2, 3});
        CHECK(trace.mana[7] == 20);
        CHECK(trace.mana[8] == 17);
        CHECK(trace.mana.back() == 17);
        CHECK(trace.path[2] == glm::vec2(64, 96));
        // The solver can still correct separation along the wall normal.
        CHECK(trace.path[7].y == doctest::Approx(trace.path.back().y));
        if (wall) {
            for (const auto& at : trace.path) CHECK(at.x <= 70.1f);
            CHECK(trace.path.back().x > 69);
            CHECK(trace.damage.empty());
            CHECK(trace.hp.back() == 40);
        } else {
            CHECK(trace.path[7] == trace.path.back());
            CHECK(trace.path.back().x == doctest::Approx(78.14214));
            CHECK(trace.path.back().y == doctest::Approx(81.85786));
            CHECK(trace.damage == std::vector<std::pair<int, int>>{{9, 7}});
            CHECK(trace.hp.back() == 33);
        }
    }
    const auto poor = replay(tape, 60, false, 1);
    CHECK(poor.mana.back() == 1);
    CHECK(poor.damage.empty());
}

TEST_CASE("motion: marker periods and early inputs count only advancing ticks") {
    Art art;
    std::string error;
    auto player = GraphPlayer::create(
        *art.sheet,
        {{"walk", "idle", Direction::S, {{0, "footstep"}, {1, "sound:heel", -2.f}}, 3},
         {"attack", "attack", Direction::E},
         {"hurt", "idle"}},
        {{"walk", "attack", "attack", 0, 2, 4}, {"walk", "hurt", "hurt", 2}}, error);
    REQUIRE_MESSAGE(player.has_value(), error);
    auto graph = *player;
    Animator a;
    a.direction = Direction::E;
    std::vector<std::string> events;
    const auto step = [&](float time = dt) {
        return graph.step(a, *art.sheet, time,
                          [&](const FrameEvent& event, int) { events.push_back(event.name); });
    };
    CHECK(graph.markerTick() == -1);
    CHECK_FALSE(graph.buffer("", 3));
    CHECK_FALSE(graph.buffer("nothing", 3));
    CHECK_FALSE(graph.buffer("attack", 0));
    REQUIRE(graph.buffer("attack", 2));
    step();
    CHECK(graph.markerTick() == 0);
    step(0);
    step(0);
    CHECK(graph.markerTick() == 0);
    CHECK(events == std::vector<std::string>{"footstep"});
    step();
    const auto travel = graph.takeMotion();
    REQUIRE(travel);
    CHECK(travel->x == doctest::Approx(-1.414214));
    CHECK(travel->y == doctest::Approx(1.414214));
    CHECK_FALSE(graph.takeMotion());
    step();
    step();
    CHECK(graph.state().name == "walk");
    CHECK(graph.markerTick() == 0);
    CHECK(events == std::vector<std::string>{"footstep", "sound:heel", "footstep"});
    CHECK_FALSE(graph.buffer("attack", 5));
    SUBCASE("a new valid early input replaces the old one") {
        graph = *player;
        REQUIRE(graph.buffer("attack", 3));
        REQUIRE(graph.buffer("hurt", 1));
        step();
        CHECK(graph.state().name == "hurt");
        CHECK(graph.entries() == 1);
    }
    SUBCASE("hitstop preserves a pending early input through the opening tick") {
        graph = *player;
        REQUIRE(graph.buffer("attack", 3));
        step();
        step(0);
        step();
        step(0);
        step();
        CHECK(graph.state().name == "attack");
        CHECK(graph.ticks() == 1);
    }
    SUBCASE("immediate signals and buffered actions share priority") {
        graph = *player;
        REQUIRE(graph.buffer("attack", 3));
        step();
        step();
        REQUIRE(graph.request("hurt"));
        step();
        CHECK(graph.state().name == "hurt");
    }
}

TEST_CASE("motion: malformed marker tracks fail validation before playback") {
    Art art;
    const auto reject = [&](std::vector<TickMarker> markers, int period = 0,
                            std::string clip = "idle") {
        std::string error;
        CHECK_FALSE(GraphPlayer::create(
            *art.sheet, {{"bad", clip, Direction::E, std::move(markers), period}}, {}, error));
        CHECK(error.find("bad") != std::string::npos);
    };
    reject({{-1, "footstep"}});
    reject({{1, "sound:a"}, {0, "sound:b"}});
    reject({{1, "footstep"}}, -1);
    reject({{3, "footstep"}}, 3);
    reject({{1, "footstep"}}, 3, "attack");
    reject({{1, "footstep"}}, 0, "walk");
    reject({{1, "footstep"}, {1, "footstep"}});
    reject({{1, "", 1.f}, {1, "", 2.f}});
    reject({{1, "", std::numeric_limits<float>::infinity()}});
    reject({{1, ""}});
    reject({{1, "sound:"}});
    reject({{1, "cast:"}});
    reject({{0, "hitbox:off"}});
    reject({{0, "hitbox:on"}});
    reject({{0, "hitbox:on"}, {0, "hitbox:off"}});
    reject({{0, "hitbox:on"}, {1, "hitbox:on"}, {2, "hitbox:off"}});
}

TEST_CASE("motion: authored holds and travel override steering for exactly one physics step") {
    Art art;
    scene::Scene level;
    level.setAssets(&art.assets);
    auto& reg = level.registry();
    auto e = level.spawn({32, 32, 0});
    auto& body = reg.emplace<physics::Body>(e);
    body.velocity = {60, 0};
    reg.emplace<scene::Sprite>(e);
    auto& a = reg.emplace<Animator>(e);
    a.direction = Direction::S;
    a.sheet = art.sheet.id();
    std::string error;
    auto player = GraphPlayer::create(
        *art.sheet, {{"move", "idle", Direction::S, {{0, "", 0.f}, {1, "", 2.f}}}}, {}, error);
    REQUIRE_MESSAGE(player.has_value(), error);
    reg.emplace<GraphPlayer>(e, *player);
    const auto& t = reg.get<scene::Transform>(e);
    level.step(dt);
    CHECK(t.x == doctest::Approx(33));
    level.step(dt);
    CHECK(t.x == doctest::Approx(33));
    a.direction = Direction::N;
    level.step(dt);
    CHECK(t.x == doctest::Approx(34.414214));
    CHECK(t.y == doctest::Approx(33.414214));
    level.step(dt);
    CHECK(t.x == doctest::Approx(35.414214));
    CHECK(t.y == doctest::Approx(33.414214));
    CHECK(body.velocity == glm::vec2(60, 0));
    // A finite marker can still overflow when converted to units/second.
    auto huge = GraphPlayer::create(
        *art.sheet, {{"huge", "idle", Direction::S, {{0, "", std::numeric_limits<float>::max()}}}},
        {}, error);
    REQUIRE(huge);
    reg.replace<GraphPlayer>(e, *huge);
    level.step(dt);
    const auto x = t.x;
    level.step(dt);
    CHECK(t.x == x);
}
} // namespace
