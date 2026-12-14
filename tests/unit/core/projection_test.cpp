// Projection and nearness maths (roadmap M2.1, ARCHITECTURE.md §4.2–4.5, §4.7), 2:1 isometric:
// the projection, nearness planes, the depth mapping, world-position reconstruction and
// snapping, including every number of the §4.5 worked example.

#include "core/projection.hpp"
#include "core/projection_glsl.hpp"
#include "gfx/shader_preprocessor.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <random>
#include <string>

namespace {

using obskur::DepthRange;
using obskur::NearnessPlane;

// The §4.5 worked example: T = L = 16, camera at the origin. A raised block covers
// x, y ∈ [0, 32) at z = 16; its visible faces are the south face at y = 32 and the east face at
// x = 32; the ground at z = 0 lies around it.
const NearnessPlane kTop = obskur::flatPlane(16.0f);
const NearnessPlane kSouth = obskur::southFacePlane(32.0f);
const NearnessPlane kEast = obskur::eastFacePlane(32.0f);
const NearnessPlane kGround = obskur::flatPlane(0.0f);

float at(const NearnessPlane& plane, float sx, float sy) {
    return plane.at({sx, sy});
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

TEST_CASE("the isometric projection: 2:1 diagonals for x and y, one pixel per unit of z") {
    CHECK(obskur::project({0.0f, 0.0f, 0.0f}) == glm::vec2(0.0f, 0.0f));
    CHECK(obskur::project({16.0f, 0.0f, 0.0f}) == glm::vec2(16.0f, 8.0f));  // east: down-right
    CHECK(obskur::project({0.0f, 16.0f, 0.0f}) == glm::vec2(-16.0f, 8.0f)); // south: down-left
    CHECK(obskur::project({0.0f, 0.0f, 16.0f}) == glm::vec2(0.0f, -16.0f)); // up
    // A cell's top is a 2T × T diamond: its bottom corner.
    CHECK(obskur::project({16.0f, 16.0f, 0.0f}) == glm::vec2(0.0f, 16.0f));
    // Every point of a view ray (x + t, y + t, z + t) lands on the same pixel; nearness grows
    // by 3t.
    const glm::vec3 p{-3.0f, 7.0f, 2.0f};
    for (float t : {-20.0f, -1.5f, 0.0f, 0.25f, 33.0f}) {
        const glm::vec3 q = p + glm::vec3(t, t, t);
        CHECK(obskur::project(q).x == doctest::Approx(obskur::project(p).x));
        CHECK(obskur::project(q).y == doctest::Approx(obskur::project(p).y));
        CHECK(obskur::nearness(q) == doctest::Approx(obskur::nearness(p) + 3.0f * t));
    }
}

TEST_CASE("nearness is 2·sy + 3·z, and every plane agrees with world points on its surface") {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> coord(-500.0f, 500.0f);
    for (int i = 0; i < 200; ++i) {
        const glm::vec3 p{coord(rng), coord(rng), coord(rng) * 0.25f};
        const glm::vec2 s = obskur::project(p);
        const float n = obskur::nearness(p);
        CHECK(near(n, 2.0f * s.y + 3.0f * p.z, 1e-3f));
        CHECK(near(obskur::flatPlane(p.z).at(s), n, 1e-3f));
        CHECK(near(obskur::southFacePlane(p.y).at(s), n, 1e-3f));
        CHECK(near(obskur::eastFacePlane(p.x).at(s), n, 1e-3f));
        // A billboard through (x0, y0) spans (1, −1, 0) and z: p lies on the one through
        // (p.x + t, p.y − t) for any t.
        CHECK(near(obskur::billboardPlane(p.x + 5.0f, p.y - 5.0f).at(s), n, 1e-3f));
    }
}

TEST_CASE("the §4.5 worked example: every nearness") {
    CHECK(kTop == NearnessPlane{0.0f, 2.0f, 48.0f});
    CHECK(kSouth == NearnessPlane{1.5f, -1.0f, 96.0f});
    CHECK(kEast == NearnessPlane{-1.5f, -1.0f, 96.0f});
    CHECK(kGround == NearnessPlane{0.0f, 2.0f, 0.0f});

    // Hero on the ground at (40, 40): foot pixel (0, 40), n = 120 − sy.
    const glm::vec3 foot{40.0f, 40.0f, 0.0f};
    CHECK(obskur::snapToPixel(foot) == glm::ivec2(0, 40));
    const NearnessPlane hero = obskur::billboardPlaneAtFoot(foot);
    CHECK(hero == NearnessPlane{0.0f, -1.0f, 120.0f});
    CHECK(hero == obskur::billboardPlane(40.0f, 40.0f));

    // At pixel (−4, 22), the south-face point (28, 32, 8), the hero (98) beats the face (68).
    CHECK(obskur::project({28.0f, 32.0f, 8.0f}) == glm::vec2(-4.0f, 22.0f));
    CHECK(at(hero, -4.0f, 22.0f) == 98.0f);
    CHECK(at(kSouth, -4.0f, 22.0f) == 68.0f);
    // At (4, 22), the east-face point (32, 28, 8), the hero (98) beats the face (68).
    CHECK(obskur::project({32.0f, 28.0f, 8.0f}) == glm::vec2(4.0f, 22.0f));
    CHECK(at(hero, 4.0f, 22.0f) == 98.0f);
    CHECK(at(kEast, 4.0f, 22.0f) == 68.0f);

    // The hero on the block at (16, 16, 16): foot pixel (0, 0), n = 48 − sy. At row −8 it beats
    // the top (56 > 32); at the foot row both are 48 (the ε tie).
    const glm::vec3 onTop{16.0f, 16.0f, 16.0f};
    CHECK(obskur::snapToPixel(onTop) == glm::ivec2(0, 0));
    const NearnessPlane upper = obskur::billboardPlaneAtFoot(onTop);
    CHECK(upper == NearnessPlane{0.0f, -1.0f, 48.0f});
    CHECK(at(upper, 0.0f, -8.0f) == 56.0f);
    CHECK(at(kTop, 0.0f, -8.0f) == 32.0f);
    CHECK(at(upper, 0.0f, 0.0f) == 48.0f);
    CHECK(at(kTop, 0.0f, 0.0f) == 48.0f);

    // The hero behind the block at (−8, −8, 0): foot pixel (0, −8). At (0, −12), the block-top
    // point (4, 4, 16) has nearness 24 and the hero −12. The block's top vertex is at row −16.
    const glm::vec3 behind{-8.0f, -8.0f, 0.0f};
    CHECK(obskur::snapToPixel(behind) == glm::ivec2(0, -8));
    const NearnessPlane back = obskur::billboardPlaneAtFoot(behind);
    CHECK(obskur::project({4.0f, 4.0f, 16.0f}) == glm::vec2(0.0f, -12.0f));
    CHECK(at(kTop, 0.0f, -12.0f) == 24.0f);
    CHECK(at(back, 0.0f, -12.0f) == -12.0f);
    CHECK(obskur::project({0.0f, 0.0f, 16.0f}) == glm::vec2(0.0f, -16.0f));

    // A pillar at (48, 48) gives 144 − sy, beating the hero at (44, 44) with 132 − sy.
    const NearnessPlane pillar = obskur::billboardPlane(48.0f, 48.0f);
    const NearnessPlane hidden = obskur::billboardPlane(44.0f, 44.0f);
    CHECK(pillar.c == 144.0f);
    CHECK(hidden.c == 132.0f);
    for (float sy = -30.0f; sy <= 60.0f; sy += 1.0f) CHECK(at(pillar, 0, sy) > at(hidden, 0, sy));
}

TEST_CASE("the §4.5 proof sketch: isometric sort, standing on a floor, and a block in front") {
    // Billboard vs billboard: the difference is 1.5·Δ(x0 + y0) on every row (sort by x + y).
    const NearnessPlane a = obskur::billboardPlane(70.0f, 10.0f);
    const NearnessPlane b = obskur::billboardPlane(30.0f, 46.0f);
    for (float sy = -40.0f; sy < 80.0f; sy += 7.0f) CHECK(at(a, 0, sy) - at(b, 0, sy) == 6.0f);

    // A billboard standing on a flat surface ties at its foot row and wins on every row above.
    const glm::vec3 foot{37.0f, 21.0f, 16.0f};
    const NearnessPlane hero = obskur::billboardPlaneAtFoot(foot);
    const NearnessPlane floor = obskur::flatPlane(foot.z);
    const float sb = obskur::project(foot).y; // 13
    CHECK(sb == 13.0f);
    CHECK(at(hero, 0, sb) == at(floor, 0, sb));
    CHECK(at(hero.biased(obskur::kUprightBias), 0, sb) > at(floor, 0, sb));
    for (float sy = sb - 24.0f; sy < sb; sy += 1.0f) CHECK(at(hero, 0, sy) > at(floor, 0, sy));

    // A billboard north-west of the raised block is hidden on the pixels they share: the top is
    // nearer than a hero at (−8, −8) everywhere it draws.
    const NearnessPlane back = obskur::billboardPlane(-8.0f, -8.0f);
    for (float x = 0.5f; x < 32.0f; x += 1.0f) {
        for (float y = 0.5f; y < 32.0f; y += 1.0f) {
            const glm::vec2 s = obskur::project({x, y, 16.0f});
            CHECK(kTop.at(s) > back.at(s));
        }
    }
    // A block behind a character never wins: the hero at (40, 40) beats both faces and the top
    // on every pixel of the block.
    const NearnessPlane front = obskur::billboardPlane(40.0f, 40.0f);
    for (float t = 0.5f; t < 32.0f; t += 1.0f) {
        for (float z = 0.5f; z < 16.0f; z += 1.0f) {
            const glm::vec2 south = obskur::project({t, 32.0f, z});
            const glm::vec2 east = obskur::project({32.0f, t, z});
            CHECK(front.at(south) > kSouth.at(south));
            CHECK(front.at(east) > kEast.at(east));
        }
        const glm::vec2 top = obskur::project({t, t, 16.0f});
        CHECK(front.at(top) > kTop.at(top));
    }
}

TEST_CASE("planeThrough finds flat, face, billboard and slanted planes from world points") {
    const auto flat = obskur::planeThrough({0, 0, 16}, {16, 0, 16}, {0, 16, 16});
    REQUIRE(flat.has_value());
    CHECK(near(flat->a, 0.0f));
    CHECK(near(flat->b, 2.0f));
    CHECK(near(flat->c, 48.0f));

    const auto south = obskur::planeThrough({0, 32, 0}, {16, 32, 0}, {0, 32, 16});
    REQUIRE(south.has_value());
    CHECK(near(south->a, 1.5f));
    CHECK(near(south->b, -1.0f));
    CHECK(near(south->c, 96.0f));

    const auto east = obskur::planeThrough({32, 0, 0}, {32, 16, 0}, {32, 0, 16});
    REQUIRE(east.has_value());
    CHECK(near(east->a, -1.5f));
    CHECK(near(east->b, -1.0f));
    CHECK(near(east->c, 96.0f));

    const auto card = obskur::planeThrough({40, 40, 0}, {48, 32, 0}, {40, 40, 24});
    REQUIRE(card.has_value());
    CHECK(near(card->a, 0.0f));
    CHECK(near(card->b, -1.0f));
    CHECK(near(card->c, 120.0f));

    // Random world planes: the plane reproduces the nearness of every point on them.
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(-300.0f, 300.0f);
    std::uniform_real_distribution<float> slope(-0.4f, 0.4f);
    for (int i = 0; i < 100; ++i) {
        const float gx = slope(rng), gy = slope(rng), z0 = u(rng) * 0.1f;
        const auto onPlane = [&](float x, float y) {
            return glm::vec3(x, y, z0 + gx * x + gy * y);
        };
        const float x0 = u(rng), y0 = u(rng);
        const auto p =
            obskur::planeThrough(onPlane(x0, y0), onPlane(x0 + 64.0f, y0), onPlane(x0, y0 + 64.0f));
        REQUIRE(p.has_value());
        for (int k = 0; k < 5; ++k) {
            const glm::vec3 q = onPlane(u(rng), u(rng));
            CHECK(near(p->at(obskur::project(q)), obskur::nearness(q), 0.05f));
        }
    }

    // Surfaces seen edge-on have no plane: one containing the view ray, and three points on
    // one line.
    CHECK_FALSE(obskur::planeThrough({0, 0, 0}, {16, 16, 16}, {0, 0, 16}).has_value());
    CHECK_FALSE(obskur::planeThrough({0, 0, 0}, {1, 1, 1}, {2, 2, 2}).has_value());
}

TEST_CASE("snapping rounds each screen coordinate once, half up") {
    CHECK(obskur::snapToPixel({0.0f, 0.0f, 0.0f}) == glm::ivec2(0, 0));
    CHECK(obskur::snapToPixel({40.0f, 40.0f, 16.0f}) == glm::ivec2(0, 24));
    CHECK(obskur::snapToPixel({10.5f, 0.0f, 0.0f}) == glm::ivec2(11, 5)); // 10.5, 5.25
    CHECK(obskur::snapToPixel({0.0f, 1.0f, 0.0f}) == glm::ivec2(-1, 1)); // −1, 0.5
    CHECK(obskur::snapToPixel({-0.51f, 0.0f, 0.0f}) == glm::ivec2(-1, 0));
    // From rounded coordinates, (x + y)/2 − z would give (10 + 4)/2 − 6 = 1 for (10.4, 4.4,
    // 5.6); rounded once, 7.4 − 5.6 = 1.8 gives 2.
    CHECK(obskur::snapToPixel({10.4f, 4.4f, 5.6f}).y == 2);
    // Moving along a view ray never changes the pixel.
    for (float t = -8.0f; t <= 8.0f; t += 0.25f) {
        CHECK(obskur::snapToPixel({3.3f + t, 20.2f + t, 4.0f + t}) == glm::ivec2(-17, 8));
    }
    // A step along a world axis moves 2:1.
    CHECK(obskur::snapToPixel({2.0f, 0.0f, 0.0f}) == glm::ivec2(2, 1));
}

TEST_CASE("billboard planes use the snapped foot row, so depth agrees with the pixels") {
    // Foot (5, 31.7, 8): sy = 18.35 − 8 = 10.35 rounds to 10, so the plane ties with the floor
    // at row 10: n = 3·(10 + 8) − sy.
    const glm::vec3 foot{5.0f, 31.7f, 8.0f};
    const NearnessPlane p = obskur::billboardPlaneAtFoot(foot);
    CHECK(p == NearnessPlane{0.0f, -1.0f, 54.0f});
    CHECK(p.at({0.0f, 10.0f}) == obskur::flatPlane(8.0f).at({0.0f, 10.0f}));
    CHECK(p.biased(obskur::kUprightBias).c == p.c + 0.5f);
}

TEST_CASE("the depth range covers the view, and depth is monotonic in nearness") {
    // A 360-row view at row 100, heights in [0, 64], no pad: nMin = 200, nMax = 2·460 + 192.
    const DepthRange r = obskur::depthRange(100.0f, 360, 0.0f, 64.0f, 0.0f);
    CHECK(r.nMin == 200.0f);
    CHECK(r.nMax == 1112.0f);
    const DepthRange padded = obskur::depthRange(100.0f, 360, -16.0f, 64.0f);
    CHECK(padded.nMin == 200.0f - 48.0f - obskur::kDepthPad);
    CHECK(padded.nMax == 1112.0f + obskur::kDepthPad);

    CHECK(obskur::depthFromNearness(r.nMax, r) == 0.0f); // nearest
    CHECK(obskur::depthFromNearness(r.nMin, r) == 1.0f); // farthest
    float previous = 2.0f;
    for (float n = r.nMin; n <= r.nMax; n += 3.5f) {
        const float d = obskur::depthFromNearness(n, r);
        CHECK(d < previous); // nearer → smaller D (GL_LEQUAL)
        CHECK(near(obskur::nearnessFromDepth(d, r), n, 1e-3f));
        previous = d;
    }

    // Every visible point lies in the range: rows 0..H−1 of the view and z in [zMin, zMax].
    for (int row : {0, 179, 359}) {
        for (float z : {0.0f, 32.0f, 64.0f}) {
            const float n = 2.0f * (100.0f + float(row) + 0.5f) + 3.0f * z;
            CHECK(n >= r.nMin);
            CHECK(n <= r.nMax);
        }
    }

    // A 24-bit depth buffer resolves a few-thousand-unit range to well under a pixel (§4.3).
    const DepthRange wide = obskur::depthRange(-2000.0f, 360, -256.0f, 1024.0f);
    constexpr double kSteps = double((1u << 24) - 1u);
    for (float n = wide.nMin; n <= wide.nMax; n += 97.3f) {
        const double d = obskur::depthFromNearness(n, wide);
        const double stored = std::round(d * kSteps) / kSteps;
        CHECK(std::abs(obskur::nearnessFromDepth(float(stored), wide) - n) < 1.0f / 256.0f);
    }
}

TEST_CASE("reconstruction recovers the world position seen at each pixel") {
    // Worked example, camera at (−40, −40): the block top seen at pixel (0, −12), whose centre
    // is (0.5, −11.5): z = 16, x = −11.5 + 16 + 0.25, y = −11.5 + 16 − 0.25.
    const DepthRange r = obskur::depthRange(-40.0f, 180, 0.0f, 32.0f);
    const glm::vec2 origin{-40.0f, -40.0f};
    const glm::ivec2 pixel = glm::ivec2(0, -12) - glm::ivec2(origin);
    const glm::vec3 top = obskur::reconstructWorld(
        pixel, obskur::depthFromNearness(kTop.at({0.5f, -11.5f}), r), origin, r);
    CHECK(near(top.z, 16.0f, 1e-3f));
    CHECK(near(top.x, 4.75f, 1e-3f));
    CHECK(near(top.y, 4.25f, 1e-3f));
    // The south face at pixel (−4, 22), centre (−3.5, 22.5): y = 32.
    const glm::ivec2 facePixel = glm::ivec2(-4, 22) - glm::ivec2(origin);
    const glm::vec3 face = obskur::reconstructWorld(
        facePixel, obskur::depthFromNearness(kSouth.at({-3.5f, 22.5f}), r), origin, r);
    CHECK(near(face.y, 32.0f, 1e-3f));
    CHECK(near(face.x, 28.5f, 1e-3f));
    CHECK(near(face.z, 7.75f, 1e-3f));

    // Round trip with a moving camera: a point on a random flat, south, east, billboard or
    // slanted surface, seen at a pixel centre, comes back from its depth.
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(-1000.0f, 1000.0f);
    std::uniform_int_distribution<int> col(0, 639), row(0, 359), kind(0, 4);
    std::uniform_real_distribution<float> height(0.0f, 128.0f);
    for (int i = 0; i < 500; ++i) {
        const glm::vec2 o{std::round(u(rng)), std::round(u(rng))};
        const DepthRange range = obskur::depthRange(o.y, 360, 0.0f, 128.0f);
        const glm::ivec2 px{col(rng), row(rng)};
        const glm::vec2 s = o + glm::vec2(px) + 0.5f;
        const float z = height(rng);
        const glm::vec3 p = obskur::worldFromNearness(s, 2.0f * s.y + 3.0f * z);
        NearnessPlane plane;
        switch (kind(rng)) {
        case 0:
            plane = obskur::flatPlane(p.z);
            break;
        case 1:
            plane = obskur::southFacePlane(p.y);
            break;
        case 2:
            plane = obskur::eastFacePlane(p.x);
            break;
        case 3:
            plane = obskur::billboardPlane(p.x, p.y);
            break;
        default:
            plane = *obskur::planeThrough(p, p + glm::vec3(16, 0, 4), p + glm::vec3(0, 16, -8));
        }
        const float d = obskur::depthFromNearness(plane.at(s), range);
        CHECK(d >= 0.0f);
        CHECK(d <= 1.0f);
        const glm::vec3 q = obskur::reconstructWorld(px, d, o, range);
        CHECK(near(q.x, p.x, 0.02f));
        CHECK(near(q.y, p.y, 0.02f));
        CHECK(near(q.z, p.z, 0.02f));
        // And it projects back onto the pixel's centre.
        CHECK(near(obskur::project(q).x, s.x, 1e-2f));
        CHECK(near(obskur::project(q).y, s.y, 1e-2f));
    }
}

TEST_CASE("the GLSL include preprocesses for both targets and guards against double inclusion") {
    const obskur::gfx::ShaderLoader load = [](std::string_view path) -> std::optional<std::string> {
        if (path == obskur::kProjectionGlslPath) return std::string(obskur::kProjectionGlsl);
        if (path == "test.frag") {
            return std::string("#include \"core/projection.glsl\"\n"
                               "#include \"core/projection.glsl\"\n"
                               "out vec4 o;\nvoid main() { o = vec4(obskurNearness(vec3(1))); }\n");
        }
        return std::nullopt;
    };
    for (auto target : {obskur::gfx::GlslTarget::Gl33Core, obskur::gfx::GlslTarget::Gles300}) {
        const auto result = obskur::gfx::preprocessShader(
            "test.frag", load,
            {.stage = obskur::gfx::ShaderStage::Fragment, .target = target, .defines = {}});
        REQUIRE_MESSAGE(result.ok(), result.error);
        const std::string& src = result.shader->source;
        // Each function appears once despite the double include.
        const auto first = src.find("float obskurNearness(");
        REQUIRE(first != std::string::npos);
        CHECK(src.find("float obskurNearness(", first + 1) == std::string::npos);
        for (const char* fn :
             {"obskurProject", "obskurPlaneNearness", "obskurDepthFromNearness",
              "obskurNearnessFromDepth", "obskurReconstructWorld", "obskurSouthFacePlane",
              "obskurEastFacePlane", "obskurBillboardPlane"}) {
            CHECK_MESSAGE(src.find(fn) != std::string::npos, fn);
        }
    }
}
