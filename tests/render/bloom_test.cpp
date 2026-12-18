#include "gfx/texture_memory.hpp"
// Pixel bloom (roadmap M7.6, ARCHITECTURE.md §9.5, §9.11): emissive texels glow into a banded,
// dithered halo that only adds light, scaled by each sprite's emissive strength; it stays off in
// unlit scenes.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "render/quad.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

// Night, moonlit; the lantern's glass is the only emissive.
std::unique_ptr<obskur::Engine> nightScene(float lanternStrength = 1.0f) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    engine->debugSprites().back().emissiveStrength = lanternStrength; // the lantern
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 23.0f;
    env.moonIntensity = 0.35f;
    env.ambient = 0.3f;
    env.lightBands = 6;
    return engine;
}

void bloom(obskur::scene::Environment& env) {
    env.bloomIntensity = 1.5f;
    env.bloomThreshold = 0.05f;
    env.bloomBands = 4;
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

struct Change {
    int brighter = 0;
    int darker = 0;
};

Change compare(const Image& before, const Image& after) {
    Change c;
    for (int y = 0; y < before.height; ++y) {
        for (int x = 0; x < before.width; ++x) {
            const int d = luma(after.at(x, y)) - luma(before.at(x, y));
            c.brighter += d > 0 ? 1 : 0;
            c.darker += d < 0 ? 1 : 0;
        }
    }
    return c;
}

glm::ivec2 pixelOf(glm::vec3 p) {
    return glm::ivec2(glm::floor(obskur::project(p) - obskur::test::lit::kCameraTopLeft));
}

} // namespace

TEST_CASE("golden: bloom gives the lantern a banded halo that only adds light") {
    auto engine = nightScene();
    REQUIRE(engine->step(1));
    const Image plain = engine->lastTarget();
    bloom(engine->scene().environment());
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& glowing = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("bloom", glowing, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    const Change c = compare(plain, glowing);
    CHECK(c.darker == 0);
    CHECK(c.brighter > 20);
    // Just beside the glass it glows; far from it nothing changed.
    const glm::ivec2 glass = pixelOf(obskur::test::lit::kLanternFoot + glm::vec3(0, 0, 14));
    CHECK(luma(glowing.at(glass.x + 5, glass.y)) > luma(plain.at(glass.x + 5, glass.y)));
    const glm::ivec2 far = pixelOf({40.0f, 40.0f, 16.0f}); // the plateau
    CHECK(glowing.at(far.x, far.y) == plain.at(far.x, far.y));
}

TEST_CASE("a sprite's emissive strength scales its bloom; 0 turns it off") {
    auto off = nightScene();
    REQUIRE(off->step(1));
    const Image plain = off->lastTarget();
    int brighter[3] = {};
    const float strengths[] = {0.0f, 1.0f, 3.0f};
    for (int i = 0; i < 3; ++i) {
        CAPTURE(strengths[i]);
        auto engine = nightScene(strengths[i]);
        bloom(engine->scene().environment());
        REQUIRE(engine->step(1));
        const Change c = compare(plain, engine->lastTarget());
        CHECK(c.darker == 0);
        brighter[i] = c.brighter;
    }
    CHECK(brighter[0] == 0);
    CHECK(brighter[1] > 0);
    CHECK(brighter[2] > brighter[1]); // a wider halo
}

TEST_CASE("bloom stays off in an unlit scene and at intensity 0") {
    auto engine = nightScene();
    obskur::scene::Environment& env = engine->scene().environment();
    REQUIRE(engine->step(1));
    const Image lit = engine->lastTarget();
    env.bloomIntensity = 0.0f;
    REQUIRE(engine->step(1));
    CHECK(compare(lit, engine->lastTarget()).brighter == 0);
    env.lit = false;
    REQUIRE(engine->step(1));
    const Image art = engine->lastTarget();
    bloom(env);
    REQUIRE(engine->step(1));
    const Image& unlit = engine->lastTarget();
    const Change c = compare(art, unlit);
    CHECK(c.brighter == 0);
    CHECK(c.darker == 0);
}

TEST_CASE("emissive strength codes: 1 is the default 0, others round to 1/256") {
    using obskur::render::glowCode;
    using obskur::render::glowStrength;
    static_assert(glowCode(1.0f) == 0);
    CHECK(glowStrength(0) == 1.0f);
    CHECK(glowStrength(glowCode(0.0f)) == 0.0f);
    CHECK(glowStrength(glowCode(2.5f)) == 2.5f);
    CHECK(glowStrength(glowCode(-3.0f)) == 0.0f);
    CHECK(glowStrength(glowCode(1000.0f)) == 255.0f);
}

TEST_CASE("generated sprite images take asset slots, so loaded assets never overwrite them") {
    auto engine = nightScene();
    Image a(4, 4, {255, 0, 0, 255});
    Image glow(4, 4, {0, 0, 0, 0});
    const std::uint32_t first = engine->addSpriteImage("test/a", a, &glow);
    // An asset added after it gets its own slot; the first keeps its region.
    const auto later = engine->assets().add<Image>("test/b", Image(6, 6, {0, 255, 0, 255}));
    REQUIRE(first != ~std::uint32_t{0});
    CHECK(later.id() != first);
    CHECK(engine->spriteImages()[first].size == glm::ivec2(4, 4));
    CHECK(engine->spriteImages()[later.id()].size == glm::ivec2(6, 6));
    // A mismatched emissive map is refused with a warning; the image is still added.
    Image wrong(2, 2, {0, 0, 0, 0});
    CHECK(engine->addSpriteImage("test/c", a, &wrong) != ~std::uint32_t{0});
}

TEST_CASE("quality disables bloom independently without changing the environment") {
    auto engine = nightScene();
    REQUIRE(engine->step(1));
    const auto plain = engine->lastTarget();
    bloom(engine->scene().environment());
    engine->setQuality({.bloom = false});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == plain);
    CHECK(engine->scene().environment().bloomIntensity == 1.5f);
    engine->setQuality({});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() != plain);
}

TEST_CASE("texture memory stays flat when repeatedly switching warmed quality presets") {
    auto engine = nightScene();
    bloom(engine->scene().environment());
    const auto& memory = obskur::gfx::textureMemory();
    const auto index = static_cast<std::size_t>(obskur::gfx::TextureGroup::Bloom);
    engine->setQuality(*obskur::render::parseQuality("low"));
    REQUIRE(engine->step(1));
    CHECK(memory.byGroup[index] == 0);
    engine->setQuality({});
    REQUIRE(engine->step(1));
    REQUIRE(memory.byGroup[index] > 0);
    const auto baseline = memory.current;
    const auto count = memory.live.size();
    obskur::gfx::resetTexturePeak();
    for (int i = 0; i < 3; ++i)
        for (auto name : {"low", "balanced", "full"}) {
            engine->setQuality(*obskur::render::parseQuality(name));
            REQUIRE(engine->step(1));
            CHECK(memory.current == baseline);
            CHECK(memory.peak == baseline);
            CHECK(memory.live.size() == count);
        }
}
