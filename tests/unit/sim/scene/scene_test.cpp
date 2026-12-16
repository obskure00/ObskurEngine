#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <chrono>

#include <ostream> // doctest prints std::string_view through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur::scene;

namespace {

struct Hit {
    entt::entity target;
    int amount;
};

struct Health {
    int value = 10;
};

} // namespace

TEST_CASE("Scene runs phases in §7.3 order and systems in registration order") {
    Scene scene;
    std::vector<std::string> log;
    // Registered out of phase order on purpose.
    scene.systems().add(Phase::Audio, "audio", [&](SystemContext&) { log.push_back("audio"); });
    scene.systems().add(Phase::Physics, "physics",
                        [&](SystemContext&) { log.push_back("physics"); });
    scene.systems().add(Phase::Input, "input", [&](SystemContext&) { log.push_back("input"); });
    scene.systems().add(Phase::Gameplay, "g1", [&](SystemContext&) { log.push_back("g1"); });
    scene.systems().add(Phase::Gameplay, "g2", [&](SystemContext&) { log.push_back("g2"); });
    scene.systems().add(Phase::Combat, "combat", [&](SystemContext& ctx) {
        CHECK(ctx.phase == Phase::Combat);
        CHECK(ctx.dt == doctest::Approx(1.0f / 60.0f));
        log.push_back("combat");
    });
    scene.systems().add(Phase::PostPhysics, "post", [&](SystemContext&) { log.push_back("post"); });
    scene.step(1.0f / 60.0f);
    CHECK(log ==
          std::vector<std::string>{"input", "g1", "g2", "physics", "post", "combat", "audio"});
    CHECK(scene.stepCount() == 1u);

    CHECK(scene.systems().remove("g1") == 1u);
    log.clear();
    scene.step(1.0f / 60.0f);
    CHECK(log == std::vector<std::string>{"input", "g2", "physics", "post", "combat", "audio"});
    CHECK(phaseName(Phase::PostPhysics) == "postPhysics");
    CHECK(scene.systems().names(Phase::Gameplay) == std::vector<std::string_view>{"g2"});
}

TEST_CASE("Systems added or removed while a phase runs take effect after it") {
    Scene scene;
    int added = 0;
    int victim = 0;
    scene.systems().add(Phase::Gameplay, "adder", [&](SystemContext& ctx) {
        if (ctx.step == 0) {
            ctx.scene.systems().add(Phase::Gameplay, "late", [&](SystemContext&) { ++added; });
            ctx.scene.systems().add(Phase::Fx, "fx-late", [&](SystemContext&) { ++added; });
            ctx.scene.systems().remove("victim");
        }
    });
    scene.systems().add(Phase::Gameplay, "victim", [&](SystemContext&) { ++victim; });
    scene.step(0.1f);
    CHECK(victim == 1); // removal waited for the end of the phase
    CHECK(added == 1);  // the Fx system ran in this step's later phase; "late" did not
    scene.step(0.1f);
    CHECK(victim == 1);
    CHECK(added == 3);
}

TEST_CASE("destroyLater destroys at the end of the phase, after events") {
    Scene scene;
    const entt::entity a = scene.spawn({1.0f, 2.0f, 3.0f});
    const entt::entity b = scene.spawn();
    bool seenInLaterSystemOfSamePhase = false;
    bool handlerSawEntity = false;
    bool aliveInNextPhase = true;

    struct Died {
        entt::entity e;
    };
    struct Listener {
        Scene* scene;
        bool* saw;
        void onDied(const Died& d) { *saw = scene->registry().valid(d.e); }
    } listener{&scene, &handlerSawEntity};
    scene.events().sink<Died>().connect<&Listener::onDied>(listener);

    scene.systems().add(Phase::Gameplay, "kill", [&](SystemContext& ctx) {
        ctx.scene.destroyLater(a);
        ctx.scene.destroyLater(a); // twice is harmless
        ctx.events.enqueue(Died{a});
    });
    scene.systems().add(Phase::Gameplay, "same-phase", [&](SystemContext& ctx) {
        seenInLaterSystemOfSamePhase = ctx.registry.valid(a);
    });
    scene.systems().add(Phase::Physics, "next-phase",
                        [&](SystemContext& ctx) { aliveInNextPhase = ctx.registry.valid(a); });
    scene.step(0.1f);
    CHECK(seenInLaterSystemOfSamePhase);
    CHECK(handlerSawEntity);
    CHECK_FALSE(aliveInNextPhase);
    CHECK_FALSE(scene.registry().valid(a));
    CHECK(scene.registry().valid(b));

    // Many at once, including entities created this step.
    Scene many;
    for (int i = 0; i < 100; ++i) many.destroyLater(many.spawn());
    many.destroyLater(entt::null);
    CHECK(many.flushDestroyed() == 100u);
    CHECK(many.registry().view<Transform>().size() == 0u);
}

TEST_CASE("Events are delivered at the end of the phase that emitted them, in emission order") {
    Scene scene;
    const entt::entity target = scene.spawn();
    scene.registry().emplace<Health>(target);
    std::vector<int> received;
    struct Receiver {
        Scene* scene;
        std::vector<int>* received;
        void onHit(const Hit& hit) {
            received->push_back(hit.amount);
            scene->registry().get<Health>(hit.target).value -= hit.amount;
        }
    } receiver{&scene, &received};
    scene.events().sink<Hit>().connect<&Receiver::onHit>(receiver);

    int healthSeenInCombat = -1;
    int healthSeenLaterInGameplay = -1;
    scene.systems().add(Phase::Gameplay, "emit", [&](SystemContext& ctx) {
        ctx.events.enqueue(Hit{target, 3});
        ctx.events.enqueue(Hit{target, 1});
    });
    scene.systems().add(Phase::Gameplay, "same", [&](SystemContext& ctx) {
        healthSeenLaterInGameplay = ctx.registry.get<Health>(target).value;
    });
    scene.systems().add(Phase::Combat, "combat", [&](SystemContext& ctx) {
        healthSeenInCombat = ctx.registry.get<Health>(target).value;
    });
    scene.step(0.1f);
    CHECK(received == std::vector<int>{3, 1});
    CHECK(healthSeenLaterInGameplay == 10); // queued, not yet delivered
    CHECK(healthSeenInCombat == 6);
}

TEST_CASE("Transforms keep their previous copy for interpolation") {
    Scene scene;
    const entt::entity e = scene.spawn({10.0f, 20.0f, 0.0f});
    auto& reg = scene.registry();
    REQUIRE(reg.all_of<PreviousTransform>(e));
    CHECK(reg.get<PreviousTransform>(e).x == 10.0f);

    scene.systems().add(Phase::Gameplay, "move", [](SystemContext& ctx) {
        for (auto [ent, t] : ctx.registry.view<Transform>().each()) t.x += 5.0f;
    });
    scene.step(0.1f);
    CHECK(reg.get<Transform>(e).x == 15.0f);
    CHECK(reg.get<PreviousTransform>(e).x == 10.0f);
    scene.step(0.1f);
    CHECK(reg.get<Transform>(e).x == 20.0f);
    CHECK(reg.get<PreviousTransform>(e).x == 15.0f);

    scene.teleport(e, {100.0f, 0.0f, 4.0f});
    CHECK(reg.get<PreviousTransform>(e).x == 100.0f);
    CHECK(reg.get<PreviousTransform>(e).z == 4.0f);

    // A Transform added by hand also gets its previous copy.
    const entt::entity f = reg.create();
    reg.emplace<Transform>(f, 1.0f, 2.0f, 3.0f);
    CHECK(reg.get<PreviousTransform>(f).y == 2.0f);
}

TEST_CASE("The scene's Rng is seeded and reachable from systems") {
    Scene a({.seed = 42});
    Scene b({.seed = 42});
    std::uint32_t va = 0;
    std::uint32_t vb = 0;
    a.systems().add(Phase::Ai, "r", [&](SystemContext& ctx) { va = ctx.rng.nextU32(); });
    b.systems().add(Phase::Ai, "r", [&](SystemContext& ctx) { vb = ctx.rng.nextU32(); });
    a.step(0.1f);
    b.step(0.1f);
    CHECK(va == vb);
}

TEST_CASE("The scene owns the world clock and the state hash covers it") {
    Scene a({.seed = 1});
    Scene b({.seed = 1});
    a.environment().dayMinutes = 1.0f; // 24 hours per simulated minute
    b.environment().dayMinutes = 1.0f;
    const float start = a.environment().timeOfDay;
    CHECK(stateHash(a) == stateHash(b));
    a.step(2.5f); // 1 hour, without any engine
    CHECK(a.environment().timeOfDay == doctest::Approx(start + 1.0f));
    CHECK(stateHash(a) != stateHash(b));
}

TEST_CASE("the scheduler times each phase and system of the last step (Profiler panel)") {
    Scene scene;
    scene.systems().add(Phase::Gameplay, "slow", [](SystemContext&) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(3);
        while (std::chrono::steady_clock::now() < until) {}
    });
    scene.systems().add(Phase::Gameplay, "quick", [](SystemContext&) {});
    scene.step(1.0f / 60.0f);
    const auto timings = scene.systems().systemTimings(Phase::Gameplay);
    REQUIRE(timings.size() == 2);
    CHECK(timings[0].name == "slow");
    CHECK(timings[0].milliseconds >= 2.5);
    CHECK(timings[1].milliseconds >= 0.0);
    CHECK(timings[1].milliseconds < timings[0].milliseconds);
    CHECK(scene.systems().phaseMilliseconds(Phase::Gameplay) >=
          timings[0].milliseconds + timings[1].milliseconds - 1e-9);
    CHECK(scene.systems().systemTimings(Phase::Audio).empty());
}
