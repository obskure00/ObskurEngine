#include "gfx/texture_memory.hpp"
// Pixel bloom (roadmap M7.6, ARCHITECTURE.md §9.5, §9.11): emissive texels glow into a banded,
// dithered halo that only adds light, scaled by each sprite's emissive strength; it stays off in
// unlit scenes.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "render/gbuffer.hpp"
#include "render/grading.hpp"
#include "render/quad.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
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

namespace {

// Replace the lantern with a three-tone flame. A separate world-space warning
// crosses the right edge of the flame, so both sprites go through every pass.
glm::ivec2 flameAndWarning(obskur::Engine& engine) {
    auto& sprites = engine.debugSprites();
    sprites.pop_back();
    auto add = [&](const Image& image, const Image& emission, glm::vec3 foot, glm::ivec2 pivot) {
        const auto region = engine.atlas().add(image);
        REQUIRE(region.has_value());
        REQUIRE(engine.atlas().setEmissive(*region, emission));
        sprites.push_back(obskur::billboardSprite(foot, pivot, *region));
    };
    Image fire(13, 20), glow(13, 20);
    for (int y = 0; y < 20; ++y) {
        int width = y < 14 ? y * 6 / 14 : 19 - y;
        for (int x = 6 - width; x <= 6 + width; ++x) {
            fire.set(x, y, {80, 30, 10, 255});
            const int d = width - std::abs(x - 6);
            glow.set(x, y,
                     d < 2   ? glm::u8vec4{198, 68, 12, 0}
                     : d < 4 ? glm::u8vec4{240, 145, 30, 0}
                             : glm::u8vec4{255, 232, 134, 0});
        }
    }
    const auto foot = obskur::test::lit::kLanternFoot;
    add(fire, glow, foot, {6, 19});
    Image mark(5, 13, {10, 5, 20, 255}), ink(5, 13);
    for (int y = 1; y < 12; ++y) {
        if (y == 8 || y == 9) continue;
        for (int x = 1; x < 4; ++x) ink.set(x, y, {164, 255, 255, 0});
    }
    add(mark, ink, foot + glm::vec3(2, 2, 0), {-3, 19});
    return pixelOf(foot);
}

void shaft(obskur::Engine& engine) {
    auto& scene = engine.scene();
    const auto e = scene.spawn({24, 56, 0});
    scene.registry().emplace<obskur::scene::LightShaft>(
        e, obskur::scene::LightShaft{
               .intensity = 2, .width = 14, .length = 70, .noise = 0, .followSun = false});
}

} // namespace

TEST_CASE("atmosphere study keeps flame detail and an overlapping warning at dusk and night") {
    auto engine = nightScene();
    const auto p = flameAndWarning(*engine);
    shaft(*engine);
    auto& env = engine->scene().environment();
    auto lut = obskur::render::identityLutStrip();
    for (int y = 0; y < lut.height; ++y)
        for (int x = 0; x < lut.width; ++x) {
            auto c = lut.at(x, y);
            c.r = static_cast<std::uint8_t>(c.r * 3 / 4);
            lut.set(x, y, c);
        }
    REQUIRE(engine->addGradingLut("cool", lut));
    env.gradeLut = "cool";
    env.gradeStrength = .4f;
    env.shaftCap = .09f;
    env.fogDensity = .25f;
    env.fogHeight = 12;
    env.fogNoise = 0;
    env.fogCap = .16f;
    env.fogColor = {174, 196, 255};
    env.bloomIntensity = 1.5f;
    env.bloomCap = .075f;
    env.bloomSpread = .65f;
    env.exposure = -.65f;
    for (bool dusk : {true, false}) {
        CAPTURE(dusk);
        env.timeOfDay = dusk ? 17.5f : 23.f;
        env.ambient = dusk ? .65f : .35f;
        engine->setQuality({.bloom = false});
        env.fogCap = 0;
        REQUIRE(engine->step(1));
        const auto clear = engine->lastTarget();
        env.fogCap = .16f;
        Image withoutBloom;
        for (bool halo : {false, true}) {
            CAPTURE(halo);
            engine->setQuality({.bloom = halo});
            REQUIRE(engine->step(1));
            const auto& frame = engine->lastTarget();
            const auto at = [&](int x, int y) { return frame.at(p.x + x, p.y + y); };
            // Sample the hot centre, orange mantle and outer tongue.
            CHECK(int(at(0, -5).g) - at(-2, -5).g > 25);
            CHECK(int(at(-2, -5).g) - at(-4, -5).g > 25);
            CHECK(at(0, -5).r < 250);
            // Both the stroke and dot must stand out from the dark outline.
            for (int y : {-12, -7}) CHECK(luma(at(5, y)) - luma(at(3, y)) > 8 * 85);
            const auto cliff = pixelOf({40, 64, 5});
            const auto top = pixelOf({40, 40, 16});
            if (!halo) {
                withoutBloom = frame;
                CHECK(frame.at(top.x, top.y) == clear.at(top.x, top.y));
                CHECK(frame.at(cliff.x, cliff.y).b > clear.at(cliff.x, cliff.y).b + 5);
            } else {
                CHECK(compare(withoutBloom, frame).brighter > 30);
            }
            const std::string name = std::string("atmosphere_") + (dusk ? "dusk" : "night") +
                                     (halo ? "_glow" : "_plain");
            const auto golden =
                obskur::test::checkGolden(name, frame, 0, obskur::test::defaultGoldenConfig());
            CHECK_MESSAGE(golden.passed, golden.message);
        }
    }
    CHECK(obskur::gfx::debugCounters().errors == 0);
}

TEST_CASE("atmosphere study isolates spread, post-dither caps, exposure and grading") {
    auto engine = nightScene();
    auto& env = engine->scene().environment();
    auto render = [&] {
        REQUIRE(engine->step(1));
        return engine->lastTarget();
    };
    const auto base = render();
    const auto p = pixelOf({40, 40, 16});
    const auto sample = [&](const Image& image) { return image.at(p.x, p.y); };
    env.exposure = 1;
    auto raised = sample(render());
    auto original = sample(base);
    REQUIRE(original.g > 0);
    CHECK(obskur::scene::srgbToLinear(raised.g) ==
          doctest::Approx(2 * obskur::scene::srgbToLinear(original.g)).epsilon(.07));
    env.exposure = 0;
    REQUIRE(engine->addGradingLut("red", Image(1024, 32, {255, 0, 0, 255})));
    env.gradeLut = "red";
    env.gradeStrength = 0;
    CHECK(render() == base);
    env.gradeStrength = .5f;
    auto tinted = sample(render());
    CHECK(std::abs(2 * int(tinted.r) - 255 - original.r) <= 1);
    CHECK(std::abs(2 * int(tinted.g) - original.g) <= 1);
    engine->setDebugView(obskur::render::DebugView::Normals);
    const auto normals = render();
    env.exposure = -4;
    env.gradeStrength = 1;
    CHECK(render() == normals);
    engine->setDebugView(obskur::render::DebugView::Final);
    env.exposure = 0;
    env.gradeLut.clear();

    // Measure the largest added red component in linear light. Allow for
    // rounding both captures to sRGB8 and the intermediate float16 target.
    const auto peak = [&](const Image& frame) {
        float high = 0;
        for (int y = 0; y < frame.height; ++y)
            for (int x = 0; x < frame.width; ++x) {
                high = std::max(high, obskur::scene::srgbToLinear(frame.at(x, y).r) -
                                          obskur::scene::srgbToLinear(base.at(x, y).r));
            }
        return high;
    };
    bloom(env);
    env.bloomCap = 0;
    CHECK(render() == base);
    env.bloomCap = .065f;
    CHECK(peak(render()) == doctest::Approx(.065).epsilon(.08));
    env.bloomCap = 64;
    env.bloomBands = 0;
    env.bloomSpread = 0;
    auto nearOnly = render();
    CHECK(compare(base, nearOnly).brighter > 0);
    env.bloomSpread = 1;
    CHECK(compare(nearOnly, render()).brighter > 30);
    env.bloomIntensity = 0;

    shaft(*engine);
    env.shaftCap = 0;
    CHECK(render() == base);
    env.shaftCap = .12f;
    CHECK(peak(render()) == doctest::Approx(.12).epsilon(.08));
    env.shaftCap = 0;
    env.fogDensity = 1;
    env.fogHeight = 64;
    env.fogNoise = 0;
    env.fogMax = 1;
    env.fogBands = 1;
    env.fogCap = 0;
    CHECK(render() == base);
    env.fogCap = .25f;
    auto fogged = sample(render());
    const float blue = obskur::scene::srgbToLinear(original.b);
    const float fog = obskur::scene::fogLight(env).b;
    REQUIRE(std::abs(fog - blue) > .025f);
    CHECK(obskur::scene::srgbToLinear(fogged.b) ==
          doctest::Approx(.75f * blue + .25f * fog).epsilon(.06));
    CHECK(obskur::gfx::debugCounters().errors == 0);
}
