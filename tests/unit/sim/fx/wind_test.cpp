// The wind field (roadmap M8.2, ARCHITECTURE.md §11) and how extraction passes sway on.

#include "render/extract.hpp"
#include "render/quad.hpp"
#include "sim/fx/wind.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace obskur;

TEST_CASE("wind: gusts swell around the mean, repeat, and roll downwind") {
    scene::Environment env;
    env.windX = 10.0f;
    env.windY = 0.0f;
    env.windGust = 0.5f;
    env.windGustHz = 0.25f;
    env.windGustScale = 64.0f;
    float lo = 10.0f, hi = 0.0f;
    for (int i = 0; i < 400; ++i) {
        const double t = i * 0.01;
        const float g = fx::gustAt(env, {0.0f, 0.0f}, t);
        CHECK(g >= 0.5f - 1e-5f);
        CHECK(g <= 1.5f + 1e-5f);
        lo = std::min(lo, g);
        hi = std::max(hi, g);
        // One period later, the same.
        CHECK(fx::gustAt(env, {0.0f, 0.0f}, t + 4.0) == doctest::Approx(g).epsilon(1e-4));
        // A point 16 units downwind sees what this one saw 1 second earlier (16 / 64 turns).
        CHECK(fx::gustAt(env, {16.0f, 0.0f}, t + 1.0) == doctest::Approx(g).epsilon(1e-4));
    }
    CHECK(lo < 0.55f);
    CHECK(hi > 1.45f);
    CHECK(fx::windAt(env, {0, 0}, 1.0).y == 0.0f);
    CHECK(fx::windAt(env, {0, 0}, 1.0).x == doctest::Approx(10.0f * fx::gustAt(env, {0, 0}, 1.0)));

    // Without gusts the wind is the mean; sway is the wind across the screen over windSway.
    env.windGust = 0.0f;
    env.windSway = 5.0f;
    CHECK(fx::windAt(env, {3, 4}, 7.0) == glm::vec2(10.0f, 0.0f));
    CHECK(fx::swayAt(env, {3, 4}, 7.0) == doctest::Approx(2.0f)); // east leans right
    env.windX = 0.0f;
    env.windY = 10.0f;
    CHECK(fx::swayAt(env, {3, 4}, 7.0) == doctest::Approx(-2.0f)); // south leans left
    env.windY = 0.0f;
    CHECK(fx::swayAt(env, {3, 4}, 7.0) == 0.0f); // calm
}

TEST_CASE("wind: sway bits round-trip in sixteenths of a pixel") {
    for (const float lean : {0.0f, 1.0f, -1.0f, 2.5f, -3.0625f, 100.0f}) {
        CHECK(render::swayLean(render::swayBits(lean)) == lean);
    }
    CHECK(render::swayLean(render::swayBits(0.03f)) == 0.0f);
    // The low bits (surface kind, flags) are untouched.
    const std::uint32_t f = render::swayBits(-2.0f) | render::kFlagUnlit | 1u;
    CHECK((f & 0xFFFFu) == (render::kFlagUnlit | 1u));
    CHECK(render::swayLean(f) == -2.0f);
}

TEST_CASE("wind: extraction pads swaying sprites by their lean") {
    scene::Scene s;
    scene::Environment& env = s.environment();
    env.windX = 20.0f;
    env.windY = 0.0f;
    env.windGust = 0.0f;
    env.windSway = 5.0f; // 4 pixels of lean per unit of sway
    render::AtlasRegion tree;
    tree.size = tree.capacity = {12, 24};
    const std::vector<render::AtlasRegion> images{tree};
    const auto still = s.spawn({0, 0, 0});
    s.registry().emplace<scene::Sprite>(still, scene::Sprite{.image = 0, .pivot = {6, 23}});
    const auto bent = s.spawn({0, 0, 0});
    s.registry().emplace<scene::Sprite>(bent,
                                        scene::Sprite{.image = 0, .pivot = {6, 23}, .sway = 0.75f});
    FrameArena arena;
    render::RenderList list;
    render::extract(s, {.origin = {-50, -50}, .target = {100, 100}, .images = images}, arena, list);
    REQUIRE(list.quads().size() == 2u);
    const auto& a = list.quads()[0];
    const auto& b = list.quads()[1];
    CHECK(render::swayLean(a.flags) == 0.0f);
    CHECK(a.rect[2] == 12);
    CHECK(render::swayLean(b.flags) == 3.0f);
    CHECK(b.rect[0] == a.rect[0] - 3);
    CHECK(b.rect[2] == 12 + 6);
    CHECK(render::uvSize(b) == glm::ivec2(12, 24)); // the texels are the same
}
