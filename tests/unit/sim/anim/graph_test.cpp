#include "sim/anim/graph.hpp"

#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include <doctest/doctest.h>
#include <filesystem>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::anim;
constexpr float dt = 1.f / 60.f;

// Use the real imported timings. Reuse the finite tag's art for two synthetic
// reaction poses, so their entry events are distinguishable in a trace.
struct Actor {
    assets::AssetManager assets{{.workers = 0}};
    SpriteSheet sheet;
    Animator a;
    std::vector<std::string> events;
    std::string error;

    Actor() {
        REQUIRE(assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) /
                                   "tests/fixtures/aseprite"));
        auto hero = assets.loadNow<SpriteSheet>("hero.json");
        REQUIRE(hero.ready());
        sheet = *hero;
        for (const std::string name : {"hurt", "death"}) {
            Clip c = sheet.clips.at(static_cast<std::size_t>(sheet.findClip("attack_e")));
            c.name = c.base = name;
            c.direction.reset();
            c.events = {{0, name}};
            sheet.clips.push_back(c);
        }
    }

    GraphPlayer player() {
        auto result = GraphPlayer::create(sheet,
                                          {{"rest", "idle"},
                                           {"move", "walk"},
                                           {"attack", "attack", Direction::E},
                                           {"hurt", "hurt"},
                                           {"dead", "death"}},
                                          {{"rest", "move", "go"},
                                           {"move", "rest", "stop"},
                                           {"rest", "attack", "swing", 2},
                                           {"move", "attack", "swing", 2},
                                           {"attack", "rest", ""},
                                           {"attack", "hurt", "damage", 3, 5, 10},
                                           {"attack", "dead", "kill", 4},
                                           {"hurt", "dead", "kill", 4},
                                           {"hurt", "rest", ""}},
                                          error);
        REQUIRE_MESSAGE(result.has_value(), error);
        return *result;
    }

    int run(GraphPlayer& p, int steps) {
        int frame = -1;
        for (int i = 0; i < steps; ++i) {
            frame =
                p.step(a, sheet, dt, [&](const FrameEvent& e, int) { events.push_back(e.name); });
        }
        return frame;
    }
};

TEST_CASE("graph: idle, movement, attack, hurt and terminal death share one event clock") {
    Actor hero;
    auto player = hero.player();
    auto other = player;
    CHECK(hero.run(player, 1) == 12);
    CHECK_FALSE(player.request(""));
    CHECK_FALSE(player.request("stop"));
    REQUIRE(player.request("go"));
    hero.a.direction = Direction::W;
    CHECK(hero.run(player, 8) == 5);
    CHECK(hero.a.flip);
    hero.a.direction = Direction::NE;
    CHECK(hero.run(player, 1) == 5);
    CHECK_FALSE(hero.a.flip);
    REQUIRE(player.request("swing"));
    hero.a.direction = Direction::N; // no attack_n, the state's fallback is east
    CHECK(hero.run(player, 4) == 15);
    CHECK(hero.a.direction == Direction::N);
    CHECK_FALSE(player.request("damage"));
    CHECK(hero.run(player, 1) == 16);
    CHECK(player.ticks() == 5);
    REQUIRE(player.request("damage"));
    hero.a.playing = false;
    CHECK(hero.run(player, 10) == 16);
    CHECK(player.ticks() == 5);
    hero.a.playing = true;
    CHECK(hero.run(player, 1) == 15);
    CHECK(player.state().name == "hurt");
    REQUIRE(player.request("kill"));
    hero.run(player, 60);
    CHECK(hero.a.finished);
    CHECK(player.state().name == "dead");
    CHECK_FALSE(player.request("go"));
    CHECK(hero.events == std::vector<std::string>{"footstep", "hitbox:on", "hurt", "death"});
    CHECK(other.ticks() == 0);
    CHECK(other.state().name == "rest");
}

TEST_CASE(
    "graph: interrupting on every attack tick preserves exactly the events already committed") {
    for (int tick = 1; tick <= 20; ++tick) {
        CAPTURE(tick);
        Actor hero;
        auto p = hero.player();
        REQUIRE(p.request("swing"));
        for (int i = 0; i < tick; ++i) {
            hero.a.direction = static_cast<Direction>(i % 8);
            hero.run(p, 1);
        }
        CHECK(p.request("damage") == (tick >= 5 && tick < 10));
        REQUIRE(p.request("kill"));
        hero.run(p, 30);
        std::vector<std::string> expected;
        if (tick >= 5) expected.emplace_back("hitbox:on");
        if (tick >= 10) expected.emplace_back("hitbox:off");
        expected.emplace_back("death");
        CHECK(hero.events == expected);
        CHECK(p.state().name == "dead");
    }
}

TEST_CASE("graph: loop and auto completion, priorities and declaration-order ties") {
    Actor hero;
    auto p = hero.player();
    hero.run(p, 120);
    CHECK(hero.a.cycles == 2);
    REQUIRE(p.request("swing"));
    REQUIRE(p.request("go"));
    hero.run(p, 20);
    CHECK(hero.a.finished);
    CHECK(p.state().name == "attack");
    CHECK(hero.run(p, 1) == 12);
    CHECK(p.state().name == "rest");
    CHECK(hero.events == std::vector<std::string>{"hitbox:on", "hitbox:off"});
    for (bool reverse : {true, false}) {
        auto tie = GraphPlayer::create(hero.sheet, {{"a", "idle"}, {"b", "walk"}, {"c", "walk"}},
                                       {{"a", "b", "first"}, {"a", "c", "second"}}, hero.error);
        REQUIRE(tie);
        CHECK(tie->request(reverse ? "second" : "first"));
        CHECK(tie->request(reverse ? "first" : "second"));
        hero.run(*tie, 1);
        CHECK(tie->state().name == "b");
    }
}

TEST_CASE("graph: bad definitions, malformed timelines and incompatible turns fail closed") {
    Actor hero;
    const auto rejects = [&](std::vector<AnimationState> states,
                             std::vector<Transition> edges = {}) {
        CHECK_FALSE(
            GraphPlayer::create(hero.sheet, std::move(states), std::move(edges), hero.error));
        CHECK_FALSE(hero.error.empty());
    };
    rejects({});
    rejects({{"", "idle"}});
    rejects({{"a", "idle"}, {"a", "walk"}});
    rejects({{"a", "attack"}});
    rejects({{"a", "idle"}}, {{"a", "b", "go"}});
    rejects({{"a", "idle"}}, {{"b", "a", "go"}});
    rejects({{"a", "idle"}}, {{"a", "a", "go", 0, -1}});
    rejects({{"a", "idle"}}, {{"a", "a", "go", 0, 3, 3}});
    rejects({{"a", "idle"}}, {{"a", "a", ""}});
    const int east = hero.sheet.findClip("walk_e");
    auto& clip = hero.sheet.clips.at(static_cast<std::size_t>(east));
    const auto original = clip;
    clip.events.clear();
    rejects({{"a", "walk"}});
    clip = original;
    ++hero.sheet.frames[4].durationMs;
    rejects({{"a", "walk"}});
    --hero.sheet.frames[4].durationMs;
    clip.repeat = 2;
    rejects({{"a", "walk"}});
    clip = original;
    clip.sequence.front() = -1;
    rejects({{"a", "walk"}});
    CHECK(timeline(hero.sheet, east).empty());
    CHECK(timeline(hero.sheet, -1).empty());
    CHECK(timeline(hero.sheet, 1234).empty());
    clip = original;
    hero.sheet.frames[4].durationMs = 0;
    CHECK(timeline(hero.sheet, east).empty());
    rejects({{"a", "walk", Direction::E}});
}

TEST_CASE("graph: an invalid cursor or facing cannot advance or consume the queued transition") {
    Actor hero;
    auto p = hero.player();
    hero.run(p, 1);
    hero.a.position = 999;
    CHECK(hero.run(p, 1) == -1);
    CHECK(p.ticks() == 1);
    REQUIRE(p.request("swing"));
    hero.a.direction = static_cast<Direction>(255);
    CHECK(hero.run(p, 1) == -1);
    CHECK(p.state().name == "rest");
    hero.a.direction = Direction::E;
    hero.a.speed = 0;
    hero.run(p, 3);
    CHECK(p.ticks() == 1);
    hero.a.speed = 1;
    CHECK(hero.run(p, 1) == 15);
    CHECK(p.state().name == "attack");
    CHECK(hero.events.empty());
}

TEST_CASE("graph: preview lists ping-pong visits and events without advancing playback") {
    Actor hero;
    auto p = hero.player();
    REQUIRE(p.request("swing"));
    const auto idle = timeline(hero.sheet, hero.sheet.findClip("idle"));
    REQUIRE(idle.size() == 4);
    CHECK(idle[3].frame == 13);
    CHECK(idle[3].startMs == 660);
    CHECK(idle[3].durationMs == 200);
    const auto hit = timeline(hero.sheet, hero.sheet.findClip("attack_e"));
    REQUIRE(hit.size() == 3);
    CHECK(hit[1].startMs == 80);
    CHECK(hit[1].events == std::vector<std::string>{"hitbox:on"});
    CHECK(p.ticks() == 0);
    hero.run(p, 5);
    ++hero.sheet.frames[16].durationMs;
    CHECK(hero.run(p, 2) == -1);
    CHECK(p.ticks() == 5);
    --hero.sheet.frames[16].durationMs;
    CHECK(hero.run(p, 5) == 17);
    CHECK(hero.events == std::vector<std::string>{"hitbox:on", "hitbox:off"});
}

TEST_CASE("graph: scene queues the full event batch before an interruption takes effect") {
    Actor hero;
    auto sheet = hero.assets.add<SpriteSheet>("actor", hero.sheet);
    scene::Scene level;
    level.setAssets(&hero.assets);
    auto& reg = level.registry();
    const auto actor = level.spawn({});
    reg.emplace<scene::Sprite>(actor);
    auto& animator = reg.emplace<Animator>(actor);
    animator.sheet = sheet.id();
    auto& graph = reg.emplace<GraphPlayer>(actor, hero.player());
    struct Listener {
        GraphPlayer& player;
        std::vector<std::string> events;
        void on(const AnimationEvent& event) {
            events.push_back(event.name);
            if (event.name == "hitbox:on") CHECK(player.request("kill"));
        }
    } listener{graph, {}};
    level.events().sink<AnimationEvent>().connect<&Listener::on>(listener);
    REQUIRE(graph.request("swing"));
    animator.speed = 10;
    auto& scale = reg.emplace<scene::TimeScale>(actor);
    scale.scale = 0;
    level.step(dt);
    CHECK(graph.ticks() == 0);
    scale.scale = 1;
    level.step(dt);
    CHECK(graph.state().name == "attack");
    CHECK(listener.events == std::vector<std::string>{"hitbox:on", "hitbox:off"});
    level.step(dt);
    CHECK(graph.state().name == "dead");
    CHECK(listener.events == std::vector<std::string>{"hitbox:on", "hitbox:off", "death"});
    level.events().sink<AnimationEvent>().disconnect<&Listener::on>(listener);
}
} // namespace
