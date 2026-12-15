// Grounding shadows (roadmap M6.1, ARCHITECTURE.md §9.8): blob shadows lie on the ground under
// each character, also below one that has jumped off a cliff, and never on its own feet, on a
// cliff face or on lower ground.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>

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
