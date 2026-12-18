// Grounding shadows (roadmap M6.1, ARCHITECTURE.md §9.8): blob shadows lie on the ground under
// each character, also below one that has jumped off a cliff, and never on its own feet, on a
// cliff face or on lower ground.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/gbuffer.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};

// On the plateau (16 high) by its south edge; in the air past that edge, 20 above the ground;
// on the ground.
constexpr glm::vec3 kOnTop{64.0f, 60.0f, 16.0f};
constexpr glm::vec3 kJumping{72.0f, 84.0f, 20.0f};
constexpr glm::vec3 kOnGround{24.0f, 100.0f, 0.0f};

std::unique_ptr<obskur::Engine> scene(bool shadows) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 12.0f;
    const auto hero = engine->atlas().add(obskur::test::tiles::makeHero({60, 120, 220, 255}));
    REQUIRE(hero.has_value());
    engine->spriteImages().push_back(*hero);
    const auto image = static_cast<std::uint32_t>(engine->spriteImages().size() - 1);
    auto& s = engine->scene();
    for (const glm::vec3 foot : {kOnTop, kJumping, kOnGround}) {
        const entt::entity e = s.spawn(foot);
        s.registry().emplace<obskur::scene::Sprite>(
            e, obskur::scene::Sprite{.image = image, .pivot = {8, 23}});
        if (shadows) s.registry().emplace<obskur::scene::BlobShadow>(e);
    }
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().blobShadows == (shadows ? 3u : 0u));
    return engine;
}

glm::u8vec4 pixelAt(const obskur::Engine& engine, glm::vec3 world) {
    const glm::ivec2 origin = engine.cameraView().origin;
    const glm::vec2 s = obskur::project(world);
    return engine.lastTarget().at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

} // namespace

TEST_CASE("blob shadows shrink and fade with height") {
    const obskur::scene::BlobShadow blob{.radius = 8.0f, .strength = 0.5f, .fadeHeight = 40.0f};
    const auto ground = obskur::scene::blobAtHeight(blob, 0.0f);
    CHECK(ground.radius == 8.0f);
    CHECK(ground.strength == 0.5f);
    const auto mid = obskur::scene::blobAtHeight(blob, 20.0f);
    CHECK(mid.radius == doctest::Approx(6.0f));
    CHECK(mid.strength == doctest::Approx(0.325f));
    const auto high = obskur::scene::blobAtHeight(blob, 400.0f);
    CHECK(high.radius == doctest::Approx(4.0f));
    CHECK(high.strength == doctest::Approx(0.15f));
}

TEST_CASE("golden: blob shadows on the ground, on a plateau and below a character off a cliff") {
    obskur::gfx::resetDebugCounters();
    const auto shadowed = scene(true);
    const auto plain = scene(false);
    const auto golden = obskur::test::checkGolden("shadow_blob_cliff", shadowed->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    CHECK(shadowed->lastTarget().at(0, 0) == kSky8);
    // The ground just in front of each foot, and the ground under the jumping character.
    const glm::vec3 offsets[] = {{2.0f, 2.0f, 0.0f}, {-2.0f, 3.0f, 0.0f}};
    for (const glm::vec3 foot : {kOnTop, kOnGround, glm::vec3{kJumping.x, kJumping.y, 0.0f}}) {
        for (const glm::vec3 offset : offsets) {
            CAPTURE(foot.x);
            CAPTURE(offset.x);
            CHECK(luma(pixelAt(*shadowed, foot + offset)) < luma(pixelAt(*plain, foot + offset)));
        }
    }
    // Not on the characters' own feet: the bottom rows of a leg, 3 pixels left of the foot.
    for (const glm::vec3 foot : {kOnTop, kOnGround, kJumping}) {
        CAPTURE(foot.y);
        for (const float up : {1.0f, 2.0f}) {
            const glm::vec3 p = foot + glm::vec3(-1.5f, 1.5f, up);
            CHECK(pixelAt(*shadowed, p) == pixelAt(*plain, p));
        }
    }
    // Not on the cliff face below the plateau character's blob, which reaches past the edge.
    for (const float z : {6.0f, 10.0f, 14.0f}) {
        CAPTURE(z);
        const glm::vec3 face{kOnTop.x, 64.0f, z};
        CHECK(pixelAt(*shadowed, face) == pixelAt(*plain, face));
    }
}

namespace {

constexpr glm::vec3 kWalkers[] = {{56.0f, 96.0f, 0.0f}, {96.0f, 112.0f, 0.0f}};

std::unique_ptr<obskur::Engine> sunScene(float hour, bool silhouettes) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = hour;
    const auto hero = engine->atlas().add(obskur::test::tiles::makeHero({60, 120, 220, 255}));
    REQUIRE(hero.has_value());
    engine->spriteImages().push_back(*hero);
    const auto image = static_cast<std::uint32_t>(engine->spriteImages().size() - 1);
    auto& s = engine->scene();
    for (const glm::vec3 foot : kWalkers) {
        const entt::entity e = s.spawn(foot);
        s.registry().emplace<obskur::scene::Sprite>(
            e, obskur::scene::Sprite{.image = image, .pivot = {8, 23}});
        if (silhouettes) s.registry().emplace<obskur::scene::SilhouetteShadow>(e);
    }
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const bool sunUp = obskur::scene::sunDirection(env).z > 0.14f;
    CHECK(engine->renderStats().silhouettes == (silhouettes && sunUp ? 2u : 0u));
    return engine;
}

// The pixels a silhouette changed near a foot (within 40 pixels), and their mean offset from
// the foot on screen. Every change must darken.
struct ShadowSpot {
    int changed = 0;
    int brighter = 0;
    glm::vec2 mean{0.0f};
};
ShadowSpot shadowNear(const obskur::Engine& shadowed, const obskur::Engine& plain, glm::vec3 foot) {
    const glm::ivec2 origin = shadowed.cameraView().origin;
    const glm::vec2 f = obskur::project(foot) - glm::vec2(origin);
    const auto& a = shadowed.lastTarget();
    const auto& b = plain.lastTarget();
    ShadowSpot spot;
    for (int y = std::max(0, int(f.y) - 40); y < std::min(a.height, int(f.y) + 40); ++y) {
        for (int x = std::max(0, int(f.x) - 40); x < std::min(a.width, int(f.x) + 40); ++x) {
            if (a.at(x, y) == b.at(x, y)) continue;
            ++spot.changed;
            if (luma(a.at(x, y)) > luma(b.at(x, y))) ++spot.brighter;
            spot.mean += glm::vec2(float(x) + 0.5f, float(y) + 0.5f) - f;
        }
    }
    if (spot.changed > 0) spot.mean /= float(spot.changed);
    return spot;
}

} // namespace

TEST_CASE("golden: silhouette shadows fall away from the sun at several hours") {
    const float hours[] = {8.0f, 12.0f, 16.0f};
    const char* const names[] = {"shadow_silhouette_08", "shadow_silhouette_12",
                                 "shadow_silhouette_16"};
    obskur::gfx::resetDebugCounters();
    for (int i = 0; i < 3; ++i) {
        CAPTURE(hours[i]);
        const auto shadowed = sunScene(hours[i], true);
        const auto plain = sunScene(hours[i], false);
        const auto golden = obskur::test::checkGolden(names[i], shadowed->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        // Darker where the shadow falls, and unchanged on the side toward the sun.
        const glm::vec3 sun = obskur::scene::sunDirection(shadowed->scene().environment());
        const glm::vec2 k = glm::vec2(sun) / sun.z;
        // The shadow points away from the sun on screen.
        const glm::vec2 away = obskur::project(glm::vec3(-k, 0.0f)) - obskur::project({});
        for (const glm::vec3 foot : kWalkers) {
            CAPTURE(foot.x);
            const ShadowSpot spot = shadowNear(*shadowed, *plain, foot);
            CHECK(spot.changed > 10);
            CHECK(spot.brighter == 0);
            CHECK(glm::dot(spot.mean, away) > 0.0f);
            const glm::vec3 toward = foot + glm::vec3(10.0f * k, 0.0f);
            CHECK(pixelAt(*shadowed, toward) == pixelAt(*plain, toward));
        }
    }
}

TEST_CASE("no silhouettes at night or while the scene is unlit") {
    const auto night = sunScene(0.0f, true);
    CHECK(night->renderStats().silhouettes == 0);
}

TEST_CASE("quality shadow fallbacks preserve size and restore the full shadow pass") {
    using namespace obskur;
    auto engine = sunScene(15.f, true);
    auto& s = engine->scene();
    const auto e = s.spawn({24, 40, 0});
    s.registry().emplace<scene::Occluder>(e, scene::Occluder{.radius = 2, .top = 20});
    s.registry().emplace<scene::BlobShadow>(e);
    REQUIRE(engine->step(1));
    const auto pixels = engine->lastTarget();
    const auto size = engine->worldLayout().targetSize;
    CHECK(engine->quality() == render::Quality{});
    CHECK(engine->renderStats().occluders == 1);
    CHECK(engine->renderStats().silhouettes == 2);
    engine->setQuality(*render::parseQuality("balanced"));
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().occluders == 0);
    CHECK(engine->renderStats().silhouettes == 2);
    engine->setQuality(*render::parseQuality("low"));
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().occluders == 0);
    CHECK(engine->renderStats().silhouettes == 0);
    CHECK(engine->renderStats().blobShadows == 1);
    CHECK(engine->worldLayout().targetSize == size);
    CHECK(engine->lastTarget() != pixels);
    engine->setQuality({});
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().occluders == 1);
    CHECK(engine->lastTarget() == pixels);
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("quality capture consumes current frame pass timings once") {
    auto engine = sunScene(15.f, true);
    const auto readings = engine->finishPassTimings();
    REQUIRE(readings.size() == engine->pipeline().passes().size() + 2);
    for (auto value : readings) CHECK(value >= 0.0);
    for (auto value : engine->finishPassTimings()) CHECK(value < 0.0);
    REQUIRE(engine->setPassEnabled("bloom", false));
    REQUIRE(engine->step(1));
    const auto next = engine->finishPassTimings();
    REQUIRE(next.size() == readings.size());
    for (std::size_t i = 0; i < next.size(); ++i) {
        CHECK((next[i] < 0.0) == (i < engine->pipeline().passes().size() &&
                                  engine->pipeline().passes()[i]->name() == "bloom"));
    }
}

TEST_CASE("soft shadow contacts fade across the rim without leaking through a floor") {
    auto engine = scene(true);
    const auto crisp = engine->gbuffer().readShadow();
    engine->setQuality({.softShadows = true});
    REQUIRE(engine->step(1));
    const auto soft = engine->gbuffer().readShadow();
    auto sample = [&](glm::vec3 p) {
        auto at = glm::ivec2(glm::floor(obskur::project(p))) - engine->cameraView().origin;
        return soft.at(at.x, at.y).r;
    };
    CHECK(sample(kOnTop + glm::vec3{2, 2, 0}) < 255);
    CHECK(sample(kOnGround + glm::vec3{2, 2, 0}) < 255);
    CHECK(sample({kJumping.x, kJumping.y, 0}) < 255);
    for (const auto foot : {kOnTop, kOnGround, kJumping})
        CHECK(sample(foot + glm::vec3{-1.5f, 1.5f, 1}) == 255);
    for (float z : {6.f, 10.f, 14.f}) CHECK(sample({64, 64, z}) == 255);
    CHECK(sample({66, 66, 0}) == 255);
    std::set<int> levels;
    int leaks = 0;
    for (int y = 0; y < soft.height; ++y)
        for (int x = 0; x < soft.width; ++x) {
            auto r = soft.at(x, y).r;
            levels.insert(r);
            if (crisp.at(x, y).r == 255 && r != 255) ++leaks;
        }
    CHECK(leaks == 0);
    CHECK(levels.size() > 8);
    engine->setQuality({});
    REQUIRE(engine->step(1));
    CHECK(engine->gbuffer().readShadow() == crisp);
}
