// Projection and nearness maths (roadmap M2.1, ARCHITECTURE.md §4.2–4.5, §4.7): the oblique
// projection, nearness planes, the depth mapping, world-position reconstruction and snapping,
// including every number of the §4.5 worked example.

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

// The §4.5 worked example: T = 16, camera at the origin. The upper level covers y ∈ [0, 32) at
// z = 16, the cliff face stands at y = 32, and the ground at z = 0 lies below.
constexpr float kT = 16.0f;
const NearnessPlane kCliffTop = obskur::flatPlane(kT);
const NearnessPlane kCliffFace = obskur::uprightPlane(2.0f * kT);
const NearnessPlane kGround = obskur::flatPlane(0.0f);

float at(const NearnessPlane& plane, float sy, float sx = 0.0f) {
    return plane.at({sx, sy});
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

TEST_CASE("the oblique projection maps flat and upright surfaces one to one") {
    CHECK(obskur::project({10.0f, 40.0f, 0.0f}) == glm::vec2(10.0f, 40.0f));
    CHECK(obskur::project({10.0f, 40.0f, 16.0f}) == glm::vec2(10.0f, 24.0f));
    // Every point of a view ray (x, y + t, z + t) lands on the same pixel; nearness grows with t.
    const glm::vec3 p{-3.0f, 7.0f, 2.0f};
    for (float t : {-20.0f, -1.5f, 0.0f, 0.25f, 33.0f}) {
        const glm::vec3 q = p + glm::vec3(0.0f, t, t);
        CHECK(obskur::project(q) == obskur::project(p));
        CHECK(obskur::nearness(q) == doctest::Approx(obskur::nearness(p) + 2.0f * t));
    }
    // Flat: Δsy = Δy. Upright: Δsy = −Δz.
    CHECK(obskur::project({0, 5, 3}).y - obskur::project({0, 2, 3}).y == 3.0f);
    CHECK(obskur::project({0, 5, 9}).y - obskur::project({0, 5, 3}).y == -6.0f);
}

TEST_CASE("nearness is sy + 2z, and the flat and upright planes agree with world points") {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> coord(-500.0f, 500.0f);
    for (int i = 0; i < 200; ++i) {
        const glm::vec3 p{coord(rng), coord(rng), coord(rng) * 0.25f};
        const glm::vec2 s = obskur::project(p);
        CHECK(near(obskur::nearness(p), s.y + 2.0f * p.z, 1e-3f));
        CHECK(near(obskur::flatPlane(p.z).at(s), obskur::nearness(p), 1e-3f));
        CHECK(near(obskur::uprightPlane(p.y).at(s), obskur::nearness(p), 1e-3f));
    }
}

TEST_CASE("the §4.5 worked example: every nearness") {
    // Cliff top sy + 32, cliff face 64 − sy, ground sy, hero on the ground at y0 = 40: 80 − sy.
    const NearnessPlane hero = obskur::uprightPlane(40.0f);
    CHECK(kCliffTop == NearnessPlane{0.0f, 1.0f, 32.0f});
    CHECK(kCliffFace == NearnessPlane{0.0f, -1.0f, 64.0f});
    CHECK(kGround == NearnessPlane{0.0f, 1.0f, 0.0f});
    CHECK(hero == NearnessPlane{0.0f, -1.0f, 80.0f});
    for (float sy : {-10.0f, 0.0f, 20.0f, 47.0f}) {
        CHECK(at(kCliffTop, sy) == sy + 32.0f);
        CHECK(at(kCliffFace, sy) == 64.0f - sy);
        CHECK(at(kGround, sy) == sy);
        CHECK(at(hero, sy) == 80.0f - sy);
    }

    // At row 20 the hero (60) beats the cliff face (44): drawn in front of it.
    CHECK(at(hero, 20.0f) == 60.0f);
    CHECK(at(kCliffFace, 20.0f) == 44.0f);
    CHECK(at(hero, 20.0f) > at(kCliffFace, 20.0f));

    // The hero on the upper level at (y0, z0) = (20, 16): 40 − sy, which beats the cliff top at
    // row 0 (40 > 32). The snapped foot gives the same plane.
    const NearnessPlane upper = obskur::uprightPlane(20.0f);
    CHECK(upper == NearnessPlane{0.0f, -1.0f, 40.0f});
    CHECK(obskur::uprightPlaneAtFoot({0.0f, 20.0f, 16.0f}) == upper);
    CHECK(at(upper, 0.0f) == 40.0f);
    CHECK(at(kCliffTop, 0.0f) == 32.0f);
    CHECK(at(upper, 0.0f) > at(kCliffTop, 0.0f));

    // A pillar at y0 = 50 and the hero just behind it at y0 = 45: 100 − sy beats 90 − sy.
    const NearnessPlane pillar = obskur::uprightPlane(50.0f);
    const NearnessPlane behind = obskur::uprightPlane(45.0f);
    CHECK(pillar.c == 100.0f);
    CHECK(behind.c == 90.0f);
    for (float sy = -30.0f; sy <= 60.0f; sy += 1.0f) CHECK(at(pillar, sy) > at(behind, sy));
}

TEST_CASE("the §4.5 proof sketch: y-sort, standing on a floor, and a platform in front") {
    // Upright vs upright: the difference is 2(y0a − y0b) on every row (y-sort).
    const NearnessPlane a = obskur::uprightPlane(70.0f);
    const NearnessPlane b = obskur::uprightPlane(64.5f);
    for (float sy = -40.0f; sy < 80.0f; sy += 7.0f) CHECK(at(a, sy) - at(b, sy) == 11.0f);

    // An upright standing on a flat surface wins above its base row, ties at it, and would lose
    // only below it, where none of its pixels are.
    const glm::vec3 foot{0.0f, 20.0f, 16.0f};
    const NearnessPlane hero = obskur::uprightPlaneAtFoot(foot);
    const NearnessPlane floor = obskur::flatPlane(foot.z);
    const float sb = obskur::project(foot).y; // 4
    CHECK(sb == 4.0f);
    CHECK(at(hero, sb) == at(floor, sb));
    CHECK(at(hero.biased(obskur::kUprightBias), sb) > at(floor, sb));
    for (float sy = sb - 24.0f; sy < sb; sy += 1.0f) CHECK(at(hero, sy) > at(floor, sy));

    // An upright on low ground behind a raised platform (top at z0 = 16 > z_base = 0): the
    // platform top wins on rows sy ≥ y0 − z0 and only there, hiding the lower body.
    const NearnessPlane low = obskur::uprightPlane(28.0f); // foot at (28, 0), base row 28
    const NearnessPlane platform = obskur::flatPlane(16.0f);
    const float cut = 28.0f - 16.0f;
    CHECK(at(low, cut) == at(platform, cut));
    for (float sy = cut + 1.0f; sy <= 28.0f; sy += 1.0f) CHECK(at(platform, sy) > at(low, sy));
    for (float sy = cut - 16.0f; sy < cut; sy += 1.0f) CHECK(at(low, sy) > at(platform, sy));

    // A platform behind the character never wins: the hero on the ground at y0 = 40, 48 px
    // tall (rows −8..40), stands south of the upper level, whose top covers y ∈ [0, 32), rows
    // [−16, 16), and whose face covers rows [16, 32]. The hero wins on every shared row.
    const NearnessPlane front = obskur::uprightPlane(40.0f);
    for (float sy = -8.0f; sy < 16.0f; sy += 0.5f) CHECK(at(front, sy) > at(kCliffTop, sy));
    for (float sy = 16.0f; sy <= 32.0f; sy += 0.5f) CHECK(at(front, sy) > at(kCliffFace, sy));
}

TEST_CASE("planeThrough finds flat, upright and slanted planes from world points") {
    const auto flat = obskur::planeThrough({0, 0, 16}, {16, 0, 16}, {0, 16, 16});
    REQUIRE(flat.has_value());
    CHECK(near(flat->a, 0.0f));
    CHECK(near(flat->b, 1.0f));
    CHECK(near(flat->c, 32.0f));

    const auto upright = obskur::planeThrough({0, 32, 0}, {16, 32, 0}, {0, 32, 16});
    REQUIRE(upright.has_value());
    CHECK(near(upright->a, 0.0f));
    CHECK(near(upright->b, -1.0f));
    CHECK(near(upright->c, 64.0f));

    // A ramp rising one level northward over two tiles: z = 16 − (y − 32)/2 for y ∈ [32, 64].
    // On screen its rows are sy = y − z = 1.5y − 32, and n = y + z = 0.5y + 32 = sy/3 + 128/3.
    const auto ramp = obskur::planeThrough({0, 32, 16}, {16, 32, 16}, {0, 64, 0});
    REQUIRE(ramp.has_value());
    CHECK(near(ramp->a, 0.0f));
    CHECK(near(ramp->b, 1.0f / 3.0f));
    CHECK(near(ramp->c, 128.0f / 3.0f));
    // An east-rising ramp has nearness changing along sx too.
    const auto east = obskur::planeThrough({0, 0, 0}, {32, 0, 16}, {0, 16, 0});
    REQUIRE(east.has_value());
    CHECK(near(east->a, 1.0f)); // n = y + x/2, sy = y − x/2 → n = sy + x
    CHECK(near(east->b, 1.0f));
    CHECK(near(east->c, 0.0f));

    // Random world planes: the plane reproduces the nearness of every point on them.
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(-300.0f, 300.0f);
    std::uniform_real_distribution<float> slope(-0.8f, 0.8f);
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

    // Surfaces seen edge-on have no plane: one facing ±x, one containing the view ray, and
    // three points on one line.
    CHECK_FALSE(obskur::planeThrough({5, 0, 0}, {5, 16, 0}, {5, 0, 16}).has_value());
    CHECK_FALSE(obskur::planeThrough({0, 0, 0}, {16, 0, 0}, {0, 8, 8}).has_value());
    CHECK_FALSE(obskur::planeThrough({0, 0, 0}, {1, 1, 1}, {2, 2, 2}).has_value());
}

TEST_CASE("snapping rounds x and y − z as one value, half up") {
    CHECK(obskur::snapToPixel({0.0f, 0.0f, 0.0f}) == glm::ivec2(0, 0));
    CHECK(obskur::snapToPixel({10.49f, 40.0f, 16.0f}) == glm::ivec2(10, 24));
    CHECK(obskur::snapToPixel({10.5f, 40.5f, 0.0f}) == glm::ivec2(11, 41));
    CHECK(obskur::snapToPixel({-0.5f, -1.5f, 0.0f}) == glm::ivec2(0, -1));
    CHECK(obskur::snapToPixel({-0.51f, 0.0f, 0.0f}) == glm::ivec2(-1, 0));
    // y and z rounded separately would give round(10.4) − round(5.6) = 10 − 6 = 4; as one
    // value y − z = 4.8 rounds to 5.
    CHECK(obskur::snapToPixel({0.0f, 10.4f, 5.6f}).y == 5);
    // And round(10.6) − round(5.4) = 11 − 5 = 6, where 5.2 rounds to 5.
    CHECK(obskur::snapToPixel({0.0f, 10.6f, 5.4f}).y == 5);
    // Moving along a view ray never changes the pixel.
    for (float t = -8.0f; t <= 8.0f; t += 0.25f) {
        CHECK(obskur::snapToPixel({3.3f, 20.2f + t, 4.0f + t}) == glm::ivec2(3, 16));
    }
}

TEST_CASE("upright planes use the snapped base row, so depth agrees with the pixels") {
    // Foot at y − z = 23.7 is drawn with its base on row 24, so the plane ties with the floor
    // at row 24, not 23.7.
    const glm::vec3 foot{5.0f, 31.7f, 8.0f};
    const NearnessPlane p = obskur::uprightPlaneAtFoot(foot);
    CHECK(p == obskur::uprightPlane(24.0f + 8.0f));
    CHECK(p.at({0.0f, 24.0f}) == obskur::flatPlane(8.0f).at({0.0f, 24.0f}));
    CHECK(p.biased(obskur::kUprightBias).c == p.c + 0.5f);
    // Unsnapped, a whole foot point gives the plain upright plane.
    CHECK(obskur::uprightPlaneAtFoot({0.0f, 40.0f, 0.0f}) == obskur::uprightPlane(40.0f));
}

TEST_CASE("the depth range covers the view, and depth is monotonic in nearness") {
    // A 640×360 view at row 100, heights in [0, 64], no pad: nMin = 100, nMax = 100 + 360 + 128.
    const DepthRange r = obskur::depthRange(100.0f, 360, 0.0f, 64.0f, 0.0f);
    CHECK(r.nMin == 100.0f);
    CHECK(r.nMax == 588.0f);
    const DepthRange padded = obskur::depthRange(100.0f, 360, -16.0f, 64.0f);
    CHECK(padded.nMin == 100.0f - 32.0f - obskur::kDepthPad);
    CHECK(padded.nMax == 588.0f + obskur::kDepthPad);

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
            const float n = (100.0f + float(row) + 0.5f) + 2.0f * z;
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
        CHECK(std::abs(obskur::nearnessFromDepth(float(stored), wide) - n) < 1.0f / 1024.0f);
    }
}

TEST_CASE("reconstruction recovers the world position seen at each pixel") {
    // Worked example at the origin: the cliff top at pixel (7, 3) is the point (7.5, 19.5, 16).
    const DepthRange r = obskur::depthRange(0.0f, 180, 0.0f, 32.0f);
    const glm::vec2 centre{7.5f, 3.5f};
    const glm::vec3 top = obskur::reconstructWorld(
        {7, 3}, obskur::depthFromNearness(kCliffTop.at(centre), r), {0.0f, 0.0f}, r);
    CHECK(near(top.x, 7.5f));
    CHECK(near(top.y, 19.5f));
    CHECK(near(top.z, 16.0f));
    // The cliff face (y0 = 32) at row 20: n = 64 − 20.5 = 43.5, z = (43.5 − 20.5)/2 = 11.5.
    const glm::vec3 face = obskur::reconstructWorld(
        {2, 20}, obskur::depthFromNearness(kCliffFace.at({2.5f, 20.5f}), r), {0.0f, 0.0f}, r);
    CHECK(near(face.y, 32.0f));
    CHECK(near(face.z, 11.5f));

    // Round trip with a moving camera: a point on a random flat, upright or slanted surface,
    // seen at a pixel centre, comes back from its depth.
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(-1000.0f, 1000.0f);
    std::uniform_int_distribution<int> col(0, 639), row(0, 359), kind(0, 2);
    std::uniform_real_distribution<float> height(0.0f, 128.0f);
    for (int i = 0; i < 500; ++i) {
        const glm::vec2 origin{std::round(u(rng)), std::round(u(rng))};
        const DepthRange range = obskur::depthRange(origin.y, 360, 0.0f, 128.0f);
        const glm::ivec2 pixel{col(rng), row(rng)};
        const glm::vec2 s = origin + glm::vec2(pixel) + 0.5f;
        // Choose a surface through a point visible at this pixel with z in range.
        const float z = height(rng);
        const glm::vec3 p = obskur::worldFromNearness(s, s.y + 2.0f * z);
        NearnessPlane plane;
        switch (kind(rng)) {
        case 0:
            plane = obskur::flatPlane(p.z);
            break;
        case 1:
            plane = obskur::uprightPlane(p.y);
            break;
        default:
            plane = *obskur::planeThrough(p, p + glm::vec3(16, 0, 4), p + glm::vec3(0, 16, -8));
        }
        const float d = obskur::depthFromNearness(plane.at(s), range);
        CHECK(d >= 0.0f);
        CHECK(d <= 1.0f);
        const glm::vec3 q = obskur::reconstructWorld(pixel, d, origin, range);
        CHECK(near(q.x, p.x, 1e-3f));
        CHECK(near(q.y, p.y, 0.02f));
        CHECK(near(q.z, p.z, 0.02f));
        // And it projects back onto the pixel's centre.
        CHECK(near(obskur::project(q).y, s.y, 1e-3f));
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
        for (const char* fn : {"obskurProject", "obskurPlaneNearness", "obskurDepthFromNearness",
                               "obskurNearnessFromDepth", "obskurReconstructWorld"}) {
            CHECK_MESSAGE(src.find(fn) != std::string::npos, fn);
        }
    }
}
