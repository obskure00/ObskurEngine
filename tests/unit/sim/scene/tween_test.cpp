// Property tweens (roadmap M9.6, ARCHITECTURE.md §7.5): component fields through meta, plain
// values, easing, delays, repeats, cancelling, and the scene stepping them.

#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/tween.hpp"

#include <doctest/doctest.h>

using namespace obskur::scene;

TEST_CASE("tweens: easing curves start at 0 and end at 1") {
    for (const Ease e : {Ease::Linear, Ease::InQuad, Ease::OutQuad, Ease::InOutQuad, Ease::InCubic,
                         Ease::OutCubic, Ease::InOutCubic, Ease::OutBack, Ease::Step}) {
        CHECK(ease(e, 0.0f) == doctest::Approx(0.0f));
        CHECK(ease(e, 1.0f) == doctest::Approx(1.0f));
    }
    CHECK(ease(Ease::InQuad, 0.5f) == doctest::Approx(0.25f));
    CHECK(ease(Ease::OutQuad, 0.5f) == doctest::Approx(0.75f));
    CHECK(ease(Ease::InOutCubic, 0.5f) == doctest::Approx(0.5f));
    CHECK(ease(Ease::OutBack, 0.7f) > 1.0f); // overshoots
    CHECK(ease(Ease::Step, 0.99f) == 0.0f);
}

TEST_CASE("tweens: component fields through meta, with delays and completion") {
    Scene scene;
    const auto e = scene.spawn({10.0f, 0.0f, 0.0f});
    auto& reg = scene.registry();
    reg.emplace<Sprite>(e);
    int done = 0;
    const Tweens::Id moving =
        scene.tweens().field(e, "Transform", "x", {20.0f, 0, 0, 0},
                             {.seconds = 1.0f, .ease = Ease::Linear, .onDone = [&] { ++done; }});
    const Tweens::Id fading =
        scene.tweens().field(e, "Sprite", "tint", {255, 0, 0, 0},
                             {.seconds = 0.5f, .ease = Ease::Linear, .delay = 0.5f});
    REQUIRE(moving != Tweens::kNone);
    REQUIRE(fading != Tweens::kNone);
    CHECK(scene.tweens().field(e, "Transform", "nope", {}) == Tweens::kNone);
    CHECK(scene.tweens().field(e, "Nope", "x", {}) == Tweens::kNone);

    for (int i = 0; i < 30; ++i) scene.step(1.0f / 60.0f);
    CHECK(reg.get<Transform>(e).x == doctest::Approx(15.0f));
    CHECK(reg.get<Sprite>(e).tint == glm::u8vec4{255, 255, 255, 255}); // still in its delay
    for (int i = 0; i < 15; ++i) scene.step(1.0f / 60.0f);
    CHECK(reg.get<Sprite>(e).tint == glm::u8vec4{255, 128, 128, 128}); // halfway, rounded
    for (int i = 0; i < 15; ++i) scene.step(1.0f / 60.0f);
    CHECK(reg.get<Transform>(e).x == 20.0f); // exactly the target at the end
    CHECK(reg.get<Sprite>(e).tint == glm::u8vec4{255, 0, 0, 0});
    CHECK(done == 1);
    CHECK_FALSE(scene.tweens().running(moving));
    CHECK(scene.tweens().size() == 0);
}

TEST_CASE("tweens: plain values, repeats, cancelling and vanished entities") {
    obskur::scene::Tweens tweens;
    entt::registry reg;
    float a = 0.0f, b = 0.0f;
    tweens.value(&a, 1.0f, {.seconds = 1.0f, .ease = Ease::Linear, .repeat = Repeat::PingPong});
    const auto id =
        tweens.value(&b, 10.0f, {.seconds = 1.0f, .ease = Ease::Linear, .repeat = Repeat::Loop});
    for (int i = 0; i < 6; ++i) tweens.step(reg, 0.25f); // 1.5 s
    CHECK(a == doctest::Approx(0.5f)); // on the way back
    CHECK(b == doctest::Approx(5.0f)); // halfway through the second loop
    tweens.cancel(id);
    tweens.step(reg, 0.25f);
    CHECK(b == doctest::Approx(5.0f));
    CHECK(tweens.size() == 1);

    Scene scene;
    const auto e = scene.spawn();
    scene.tweens().field(e, "Transform", "y", {8, 0, 0, 0}, {.seconds = 1.0f});
    scene.tweens().field(e, "Transform", "z", {8, 0, 0, 0}, {.seconds = 1.0f});
    scene.step(1.0f / 60.0f);
    scene.registry().destroy(e);
    scene.step(1.0f / 60.0f); // ends quietly
    CHECK(scene.tweens().size() == 0);
    const auto f = scene.spawn();
    scene.tweens().field(f, "Transform", "x", {8, 0, 0, 0}, {.seconds = 1.0f});
    scene.tweens().cancel(f);
    CHECK(scene.tweens().size() == 0);
}
