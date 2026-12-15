// Colour grading and the vignette (roadmap M7.2, ARCHITECTURE.md §9.11): an identity LUT with
// the vignette off leaves the frame bit-exact; two LUTs blend by the environment's weight; the
// vignette darkens the corners in bands and leaves the centre alone.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/grading.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

std::unique_ptr<obskur::Engine> litScene() {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 16.0f;
    auto& scene = engine->scene();
    const entt::entity light = scene.spawn({88.0f, 72.0f, 16.0f});
    scene.registry().emplace<obskur::scene::Light>(
        light,
        obskur::scene::Light{.color = {255, 170, 90, 255}, .intensity = 2.0f, .radius = 64.0f});
    return engine;
}

// A strip that maps every texel through f (sRGB 0–1 in and out).
template <typename F>
obskur::assets::Image strip(F&& f) {
    obskur::assets::Image s = obskur::render::identityLutStrip();
    for (int y = 0; y < s.height; ++y) {
        for (int x = 0; x < s.width; ++x) {
            const glm::vec3 c = f(glm::vec3(glm::u8vec3(s.at(x, y))) / 255.0f);
            const glm::vec3 q = glm::round(glm::clamp(c, 0.0f, 1.0f) * 255.0f);
            s.set(x, y, glm::u8vec4(glm::u8vec3(q), 255));
        }
    }
    return s;
}

// Warm: more red, less blue, a little lift. Night: dark and blue, desaturated.
const auto kWarm = [](glm::vec3 c) {
    return glm::vec3(c.r * 1.1f + 0.03f, c.g * 1.0f + 0.02f, c.b * 0.8f);
};
const auto kNight = [](glm::vec3 c) {
    const float grey = 0.3f * c.r + 0.59f * c.g + 0.11f * c.b;
    const glm::vec3 d = glm::mix(c, glm::vec3(grey), 0.6f);
    return glm::vec3(d.r * 0.55f, d.g * 0.65f, d.b * 0.9f + 0.04f);
};

int differing(const obskur::assets::Image& a, const obskur::assets::Image& b) {
    int n = 0;
    for (int y = 0; y < a.height; ++y) {
        for (int x = 0; x < a.width; ++x) n += a.at(x, y) == b.at(x, y) ? 0 : 1;
    }
    return n;
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

} // namespace

TEST_CASE("an identity LUT with the vignette off leaves the frame bit-exact") {
    auto engine = litScene();
    REQUIRE(engine->step(1));
    const obskur::assets::Image plain = engine->lastTarget();
    obskur::scene::Environment& env = engine->scene().environment();
    env.gradeLut = std::string(obskur::Engine::kIdentityLut);
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == plain);
    // Two identity LUTs (a 32³ one and a 17³ one) blended half and half: still exact.
    REQUIRE(engine->addGradingLut("identity17", obskur::render::identityLutStrip(17)));
    env.gradeLutB = "identity17";
    env.gradeBlend = 0.5f;
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == plain);
    CHECK(obskur::gfx::debugCounters().errors == 0);
}

TEST_CASE("golden: grading through one LUT and a blend of two") {
    auto engine = litScene();
    REQUIRE(engine->addGradingLut("warm", strip(kWarm)));
    REQUIRE(engine->addGradingLut("night", strip(kNight)));
    obskur::scene::Environment& env = engine->scene().environment();
    env.gradeLut = "warm";
    REQUIRE(engine->step(1));
    const obskur::assets::Image warm = engine->lastTarget();
    auto golden =
        obskur::test::checkGolden("grade_warm", warm, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    env.gradeLutB = "night";
    env.gradeBlend = 1.0f;
    REQUIRE(engine->step(1));
    const obskur::assets::Image night = engine->lastTarget();
    env.gradeBlend = 0.0f;
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == warm); // weight 0: A alone
    env.gradeBlend = 0.5f;
    REQUIRE(engine->step(1));
    const obskur::assets::Image& half = engine->lastTarget();
    golden = obskur::test::checkGolden("grade_blend", half, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // The blend lies between the two, channel by channel (one code of rounding).
    int outside = 0;
    for (int y = 0; y < half.height; ++y) {
        for (int x = 0; x < half.width; ++x) {
            for (int c = 0; c < 3; ++c) {
                const int a = warm.at(x, y)[c];
                const int b = night.at(x, y)[c];
                const int h = half.at(x, y)[c];
                outside += (h < std::min(a, b) - 1 || h > std::max(a, b) + 1) ? 1 : 0;
            }
        }
    }
    CHECK(outside == 0);
    CHECK(differing(half, warm) > 1000);
    CHECK(differing(half, night) > 1000);
}

TEST_CASE("a missing LUT grades as the identity") {
    auto engine = litScene();
    REQUIRE(engine->step(1));
    const obskur::assets::Image plain = engine->lastTarget();
    engine->scene().environment().gradeLut = "luts/missing.png";
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == plain);
    CHECK(engine->gradingLut("luts/missing.png") == nullptr);
}

TEST_CASE("golden: the vignette darkens the corners in bands and leaves the centre") {
    auto engine = litScene();
    REQUIRE(engine->step(1));
    const obskur::assets::Image plain = engine->lastTarget();
    obskur::scene::Environment& env = engine->scene().environment();
    env.vignetteStrength = 0.7f;
    env.vignetteColor = {12, 8, 24};
    REQUIRE(engine->step(1));
    const obskur::assets::Image& v = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("vignette", v, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // The middle third is untouched; corners are darker; nothing gets lighter.
    for (int y = v.height / 3; y < 2 * v.height / 3; ++y) {
        for (int x = v.width / 3; x < 2 * v.width / 3; ++x) CHECK(v.at(x, y) == plain.at(x, y));
    }
    int lighter = 0;
    for (int y = 0; y < v.height; ++y) {
        for (int x = 0; x < v.width; ++x)
            lighter += luma(v.at(x, y)) > luma(plain.at(x, y)) ? 1 : 0;
    }
    CHECK(lighter == 0);
    CHECK(luma(v.at(0, 0)) < luma(plain.at(0, 0)));
    CHECK(luma(v.at(v.width - 1, v.height - 1)) < luma(plain.at(v.width - 1, v.height - 1)));
    // Over the flat sky the vignette shows only a few distinct steps.
    std::set<std::uint32_t> skyShades;
    for (int x = 0; x < v.width; ++x) {
        const glm::u8vec4 c = v.at(x, 0);
        skyShades.insert(std::uint32_t(c.r) << 16 | std::uint32_t(c.g) << 8 | c.b);
    }
    CHECK(skyShades.size() <= 5);
}
