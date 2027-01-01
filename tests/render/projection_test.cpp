// The GLSL projection include matches core/projection.hpp (roadmap M2.1, ARCHITECTURE.md
// §4.2–4.4). A fragment shader evaluates the include's functions once per pixel on inputs made
// from the pixel's coordinates, writes each float's bits as RGBA8, and the test compares them
// with the C++ functions on the same inputs.

#include "render_fixture.hpp"

#include "core/projection.hpp"
#include "core/projection_glsl.hpp"
#include "gfx/device.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

namespace {

namespace gfx = obskur::gfx;
using obskur::test::makeRenderEngine;

constexpr glm::ivec2 kSize{64, 48};
// A shader may divide by multiplying by the rounded reciprocal. Generate the
// same depth inputs on both sides before testing the projection itself.
constexpr float kDepthStep = 1.0f / float(kSize.x * kSize.y);
constexpr glm::vec2 kOrigin{-123.0f, 456.0f};
constexpr obskur::NearnessPlane kPlane{0.25f, -1.0f / 3.0f, 87.5f};
const obskur::DepthRange kRange = obskur::depthRange(kOrigin.y, kSize.y, -32.0f, 96.0f);

constexpr std::string_view kVertex = R"(
void main() {
    // One triangle that covers the whole target.
    vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID >> 1) * 4 - 1));
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

// uCase selects what each pixel writes; the inputs are exact functions of the pixel.
constexpr std::string_view kFragment = R"(
#include "core/projection.glsl"
uniform int uCase;
uniform ivec2 uSize;
uniform float uDepthStep;
uniform vec2 uOrigin;
uniform vec3 uPlane;
uniform vec2 uRange;
layout(location = 0) out vec4 oColor;
void main() {
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uSize.y);
    vec2 s = obskurPixelCentre(pixel, uOrigin);
    vec3 world = vec3(float(pixel.x * 3 - 50) + 0.25, float(pixel.y * 5 - 70), float(pixel.x - pixel.y) * 0.5);
    float depth = float(pixel.x * uSize.y + pixel.y) * uDepthStep;
    float v = 0.0;
    if (uCase == 0) v = float(pixel.x * 1000 + pixel.y);
    else if (uCase == 1) v = obskurPlaneNearness(uPlane, s);
    else if (uCase == 2) v = obskurDepthFromNearness(obskurNearness(world) + 500.0, uRange);
    else if (uCase == 3) v = obskurProject(world).y;
    else if (uCase == 4) v = obskurReconstructWorld(pixel, depth, uOrigin, uRange).x;
    else if (uCase == 5) v = obskurReconstructWorld(pixel, depth, uOrigin, uRange).y;
    else if (uCase == 6) v = obskurReconstructWorld(pixel, depth, uOrigin, uRange).z;
    else if (uCase == 7) v = obskurPlaneNearness(obskurFlatPlane(world.z), s);
    else if (uCase == 8) v = obskurPlaneNearness(obskurSouthFacePlane(world.y), s);
    else if (uCase == 9) v = obskurPlaneNearness(obskurEastFacePlane(world.x), s);
    else if (uCase == 10) v = obskurPlaneNearness(obskurBillboardPlane(world.x, world.y), s);
    else if (uCase == 11) v = obskurProject(world).x;
    uint b = floatBitsToUint(v);
    oColor = vec4(uvec4(b, b >> 8u, b >> 16u, b >> 24u) & 255u) / 255.0;
}
)";

float decode(glm::u8vec4 c) {
    const std::uint32_t bits = std::uint32_t(c.r) | std::uint32_t(c.g) << 8 |
                               std::uint32_t(c.b) << 16 | std::uint32_t(c.a) << 24;
    float v;
    std::memcpy(&v, &bits, sizeof v);
    return v;
}

float expected(int which, glm::ivec2 pixel) {
    const glm::vec2 s = kOrigin + glm::vec2(pixel) + 0.5f;
    const glm::vec3 world{float(pixel.x * 3 - 50) + 0.25f, float(pixel.y * 5 - 70),
                          float(pixel.x - pixel.y) * 0.5f};
    const float depth = float(pixel.x * kSize.y + pixel.y) * kDepthStep;
    switch (which) {
    case 0:
        return float(pixel.x * 1000 + pixel.y);
    case 1:
        return kPlane.at(s);
    case 2:
        return obskur::depthFromNearness(obskur::nearness(world) + 500.0f, kRange);
    case 3:
        return obskur::project(world).y;
    case 4:
        return obskur::reconstructWorld(pixel, depth, kOrigin, kRange).x;
    case 5:
        return obskur::reconstructWorld(pixel, depth, kOrigin, kRange).y;
    case 6:
        return obskur::reconstructWorld(pixel, depth, kOrigin, kRange).z;
    case 7:
        return obskur::flatPlane(world.z).at(s);
    case 8:
        return obskur::southFacePlane(world.y).at(s);
    case 9:
        return obskur::eastFacePlane(world.x).at(s);
    case 10:
        return obskur::billboardPlane(world.x, world.y).at(s);
    case 11:
        return obskur::project(world).x;
    default:
        return 0.0f;
    }
}

} // namespace

TEST_CASE("the GLSL projection include matches the C++ maths on the GPU") {
    auto engine = makeRenderEngine(glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));

    const gfx::ShaderLoader load = [](std::string_view path) -> std::optional<std::string> {
        if (path == obskur::kProjectionGlslPath) return std::string(obskur::kProjectionGlsl);
        if (path == "test/projection.vert") return std::string(kVertex);
        if (path == "test/projection.frag") return std::string(kFragment);
        return std::nullopt;
    };
    const auto vs = gfx::preprocessShader("test/projection.vert", load,
                                          {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    const auto fs = gfx::preprocessShader("test/projection.frag", load,
                                          {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    REQUIRE_MESSAGE(vs.ok(), vs.error);
    REQUIRE_MESSAGE(fs.ok(), fs.error);
    std::string error;
    const auto program = gfx::Program::build("projection test", *vs.shader, *fs.shader, &error);
    REQUIRE_MESSAGE(program.has_value(), error);

    gfx::Texture color = gfx::Texture::create2D({.size = kSize, .label = "projection values"});
    gfx::Framebuffer target = gfx::Framebuffer::create("projection test");
    target.attachColor(0, color);
    REQUIRE_MESSAGE(target.complete(), target.incompleteReason());
    gfx::VertexArray vao = gfx::VertexArray::create("projection test");

    program->setIVec2("uSize", kSize);
    program->setFloat("uDepthStep", kDepthStep);
    program->setVec2("uOrigin", kOrigin);
    program->setVec3("uPlane", {kPlane.a, kPlane.b, kPlane.c});
    program->setVec2("uRange", {kRange.nMin, kRange.nMax});

    for (int which = 0; which <= 11; ++which) {
        CAPTURE(which);
        target.bind();
        gfx::setViewport(kSize);
        program->setInt("uCase", which);
        gfx::draw(vao, gfx::Primitive::Triangles, 0, 3);
        const obskur::assets::Image image = gfx::readImage(kSize);

        int mismatches = 0;
        for (int row = 0; row < kSize.y; ++row) {
            for (int col = 0; col < kSize.x; ++col) {
                const float gpu = decode(image.at(col, row));
                const float cpu = expected(which, {col, row});
                // GPU float maths may fuse or reorder; allow a few ulps of the magnitude.
                const float tolerance = 1e-5f * std::max(1.0f, std::abs(cpu));
                if (!(std::abs(gpu - cpu) <= tolerance)) {
                    if (++mismatches <= 5) {
                        MESSAGE("pixel (" << col << ", " << row << "): GPU " << gpu << ", CPU "
                                          << cpu);
                    }
                }
            }
        }
        CHECK(mismatches == 0);
    }
    gfx::bindDefaultFramebuffer();
}
