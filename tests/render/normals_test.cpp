// Normal and emissive maps (roadmap M5.2, ARCHITECTURE.md §9.4, §9.6): the parallel material
// arrays feed the G-buffer's N (encoded world normal, specular in alpha) and E. Every quad's
// tangent-to-world basis comes from its nearness plane; texels without a normal map get the
// surface's analytic normal, billboards (0.42, 0.42, 0.8).

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/gbuffer.hpp"
#include "render/surface.hpp"

#include <doctest/doctest.h>

#include <glm/geometric.hpp>

#include <cmath>
#include <ostream>
#include <string>
#include <vector>

namespace {

using obskur::NearnessPlane;
using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

bool near(glm::vec3 a, glm::vec3 b) {
    return glm::length(a - b) < 1e-5f;
}

glm::u8vec4 encoded(glm::vec3 n, std::uint8_t specular = 0) {
    const glm::vec3 e = obskur::render::encodeNormal(n);
    return {std::uint8_t(e.x), std::uint8_t(e.y), std::uint8_t(e.z), specular};
}

} // namespace

TEST_CASE("surface bases from nearness planes match §9.6") {
    using obskur::render::surfaceBasis;
    const float h = std::sqrt(0.5f);
    const auto flat = surfaceBasis(obskur::flatPlane(16.0f));
    CHECK(near(flat.right, {h, -h, 0}));
    CHECK(near(flat.up, {-h, -h, 0}));
    CHECK(near(flat.toward, {0, 0, 1}));
    const auto south = surfaceBasis(obskur::southFacePlane(32.0f));
    CHECK(near(south.right, {1, 0, 0}));
    CHECK(near(south.up, {0, 0, 1}));
    CHECK(near(south.toward, {0, 1, 0}));
    const auto east = surfaceBasis(obskur::eastFacePlane(32.0f));
    CHECK(near(east.right, {0, -1, 0}));
    CHECK(near(east.up, {0, 0, 1}));
    CHECK(near(east.toward, {1, 0, 0}));
    const auto billboard = surfaceBasis(obskur::billboardPlane(40.0f, 8.0f));
    CHECK(near(billboard.right, {h, -h, 0}));
    CHECK(near(billboard.up, {0, 0, 1}));
    CHECK(near(billboard.toward, {h, h, 0}));
    // A ramp rising north (z grows as y falls): its normal leans south and up.
    const auto ramp =
        obskur::planeThrough({0.0f, 16.0f, 0.0f}, {16.0f, 16.0f, 0.0f}, {0.0f, 0.0f, 16.0f});
    REQUIRE(ramp.has_value());
    CHECK(near(surfaceBasis(*ramp).toward, glm::normalize(glm::vec3(0, 1, 1))));

    CHECK(near(obskur::render::defaultNormal(obskur::billboardPlane(0.0f, 0.0f)),
               glm::normalize(glm::vec3(0.42f, 0.42f, 0.8f))));
    CHECK(near(obskur::render::defaultNormal(obskur::southFacePlane(0.0f)), {0, 1, 0}));
    // A tangent-space normal leaning right on a south face leans east.
    CHECK(near(obskur::render::worldNormal(south, {1, 0, 1}), glm::normalize(glm::vec3(1, 1, 0))));
}

TEST_CASE("golden: G-buffer normals and emissive of devart terrain, characters and a lantern") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();

    obskur::test::lit::build(*engine);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image n = engine->gbuffer().read(1);
    const Image e = engine->gbuffer().read(2);
    const auto gn =
        obskur::test::checkGolden("gbuffer_normal", n, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(gn.passed, gn.message);
    const auto ge =
        obskur::test::checkGolden("gbuffer_emissive", e, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(ge.passed, ge.message);

    const glm::ivec2 origin = engine->cameraView().origin;
    const auto px = [&](const Image& image, glm::vec3 world) {
        const glm::vec2 s = obskur::project(world);
        return image.at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
    };
    // The sky keeps the cleared default normal and no emissive.
    CHECK(n.at(0, 0) == glm::u8vec4(128, 128, 255, 0));
    CHECK(e.at(0, 0) == glm::u8vec4(0, 0, 0, 0));
    // The plain hero's body: the billboard default.
    CHECK(px(n, {104.0f, 104.0f, 10.0f}) ==
          encoded(obskur::render::defaultNormal(obskur::billboardPlane(104.0f, 104.0f))));
    // The lantern's glass glows; its cap shines.
    // E's alpha carries the sprite's emissive strength for bloom (M7.6): 1 is 32.
    CHECK(px(e, {72.0f, 120.0f, 14.0f}) == glm::u8vec4(obskur::test::lit::kGlow.r,
                                                       obskur::test::lit::kGlow.g,
                                                       obskur::test::lit::kGlow.b, 32));
    CHECK(px(n, {72.0f, 120.0f, 19.0f}).a == 220);
    // The glow adds to the lit glass in the final frame.
    const glm::u8vec4 lit = px(engine->lastTarget(), {72.0f, 120.0f, 14.0f});
    CHECK(lit.r == 255);
    CHECK(lit.g > obskur::test::lit::kGlass.g);
}
