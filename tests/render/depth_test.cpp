// Depth in the sprite pipeline (roadmap M2.2, ARCHITECTURE.md §4.3–4.7), 2:1 isometric: the §4.5
// worked example as a golden built from hand-placed quads (hero in front of the block's corner,
// hero on the block, hero behind it, hero behind the pillar), submitted in an order painter's
// algorithm would get wrong; a CPU depth-buffer reference; reconstruction from the depth buffer;
// stable tie order; depthBias and the overlay layer.

#include "depth_reference.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/quad.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::Engine;
using obskur::NearnessPlane;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::render::Layer;
using obskur::test::makeRenderEngine;
using obskur::test::Quad;
using obskur::test::referenceFrame;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};
constexpr glm::vec2 kCamera{-130.0f, -50.0f};
constexpr glm::ivec2 kPivot{8, 23}; // the devart character's pivot: bottom row, centre

glm::u8vec4 shade(glm::u8vec4 base, int amount) {
    for (int i = 0; i < 3; ++i) base[i] = std::uint8_t(std::clamp(int(base[i]) + amount, 0, 255));
    return base;
}

bool within(float v, float lo, float hi) {
    return v >= lo && v < hi;
}

// A surface drawn in projection (§4.2): the image covers the rectangle at pos (projected
// pixels) of the given size; a texel is opaque where the world point its centre shows on
// `plane` lies inside the surface. A 4-unit checker in world space makes shifts visible.
Image makeSurface(glm::ivec2 pos, glm::ivec2 size, const NearnessPlane& plane,
                  const std::function<bool(glm::vec3)>& inside, glm::u8vec4 base) {
    Image image(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const glm::vec2 s = glm::vec2(pos + glm::ivec2(x, y)) + 0.5f;
            const glm::vec3 w = obskur::worldFromNearness(s, plane.at(s));
            if (!inside(w)) continue;
            const int checker =
                (int(std::floor(w.x / 4)) + int(std::floor(w.y / 4)) + int(std::floor(w.z / 4))) &
                1;
            image.set(x, y, shade(base, checker ? -16 : 0));
        }
    }
    return image;
}

// A 16×24 character silhouette with a dark outline: transparent corners above the shoulders
// and between the feet.
Image makeHero(glm::u8vec4 base) {
    Image image(16, 24);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool head = y < 8 && (x < 4 || x > 11);
            const bool gap = y > 19 && x > 6 && x < 9;
            if (head || gap) continue;
            const bool edge = x == 0 || x == 15 || y == 0 || y == 23;
            image.set(x, y, shade(base, edge ? -50 : ((x + y) % 3) * 10));
        }
    }
    return image;
}

Image makeCard(int w, int h, glm::u8vec4 base) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool edge = x == 0 || y == 0 || x == w - 1 || y == h - 1;
            image.set(x, y, shade(base, edge ? -40 : ((x / 3 + y / 3) % 2) * -12));
        }
    }
    return image;
}

// The §4.5 scene: T = L = 16; a raised block covers x, y ∈ [0, 32) at z = 16 with its south face
// at y = 32 and its east face at x = 32; the ground at z = 0 lies around it.
struct WorkedExample {
    Image ground =
        makeSurface({-128, -32}, {256, 128}, obskur::flatPlane(0.0f),
                    [](glm::vec3 w) { return within(w.x, -32, 96) && within(w.y, -32, 96); },
                    {70, 120, 60, 255});
    Image top = makeSurface({-32, -16}, {64, 32}, obskur::flatPlane(16.0f),
                            [](glm::vec3 w) { return within(w.x, 0, 32) && within(w.y, 0, 32); },
                            {150, 140, 110, 255});
    Image south = makeSurface({-32, 0}, {32, 32}, obskur::southFacePlane(32.0f),
                              [](glm::vec3 w) { return within(w.x, 0, 32) && within(w.z, 0, 16); },
                              {110, 85, 70, 255});
    Image east = makeSurface({0, 0}, {32, 32}, obskur::eastFacePlane(32.0f),
                             [](glm::vec3 w) { return within(w.y, 0, 32) && within(w.z, 0, 16); },
                             {80, 62, 52, 255});
    Image heroA = makeHero({220, 60, 60, 255}); // on the ground in front of the corner
    Image heroB = makeHero({60, 120, 220, 255}); // on the block
    Image heroC = makeHero({200, 90, 200, 255}); // behind the block, right of the hero on it
    Image heroD = makeHero({230, 200, 60, 255}); // behind the pillar
    Image pillar = makeCard(10, 40, {180, 180, 190, 255});
    std::vector<Quad> quads;

    explicit WorkedExample(Engine& engine) {
        const auto add = [&](const Image& image) {
            const auto r = engine.atlas().add(image);
            REQUIRE(r.has_value());
            return *r;
        };
        const AtlasRegion rGround = add(ground), rTop = add(top), rSouth = add(south),
                          rEast = add(east);
        const AtlasRegion rA = add(heroA), rB = add(heroB), rC = add(heroC), rD = add(heroD),
                          rPillar = add(pillar);

        // Submitted far from sorted: characters first and the ground last, and the pillar before
        // the hero behind it. Painter's order would bury every hero; depth must not. The pillar
        // pair keeps the §4.5 nearness (x + y = 96 and 88) but sits 80 px right on screen.
        quads.push_back({obskur::billboardSprite({88.0f, 8.0f, 0.0f}, {5, 39}, rPillar), &pillar});
        quads.push_back({obskur::billboardSprite({84.0f, 4.0f, 0.0f}, kPivot, rD), &heroD});
        quads.push_back({obskur::billboardSprite({40.0f, 40.0f, 0.0f}, kPivot, rA), &heroA});
        quads.push_back({obskur::billboardSprite({16.0f, 16.0f, 16.0f}, kPivot, rB), &heroB});
        quads.push_back({obskur::billboardSprite({-2.0f, -14.0f, 0.0f}, kPivot, rC), &heroC});
        quads.push_back({obskur::southFaceSprite({-32, 0}, 32.0f, rSouth), &south});
        quads.push_back({obskur::eastFaceSprite({0, 0}, 32.0f, rEast), &east});
        quads.push_back({obskur::flatSprite({-32, -16}, 16.0f, rTop), &top});
        quads.push_back({obskur::flatSprite({-128, -32}, 0.0f, rGround), &ground});
        for (const Quad& q : quads) engine.debugSprites().push_back(q.sprite);
    }
};

glm::u8vec4 pixelAt(const Engine& engine, glm::ivec2 projected) {
    const glm::ivec2 p = projected - engine.cameraView().origin;
    return engine.lastTarget().at(p.x, p.y);
}

void requireMatch(const Image& actual, const Image& expected) {
    const auto diff = obskur::test::compareImages(actual, expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, actual, expected, 0));
}

} // namespace

TEST_CASE("golden: the §4.5 worked example resolves by depth, whatever the submission order") {
    auto engine = makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, kCamera);
    obskur::gfx::resetDebugCounters();
    const WorkedExample scene(*engine);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    const Image& frame = engine->lastTarget();
    const auto golden = obskur::test::checkGolden("depth_worked_example", frame, 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // And it matches a CPU depth-buffer composite exactly.
    requireMatch(frame, referenceFrame(scene.quads, {frame.width, frame.height},
                                       engine->cameraView().origin, engine->depthRange(), kSky8));

    // The hero at (40, 40) (columns −8..7, rows 16..39) beats the south face at (−2, 22) and the
    // east face at (2, 22), both of which cover those pixels.
    CHECK(pixelAt(*engine, {-2, 22}) == scene.heroA.at(6, 6));
    CHECK(pixelAt(*engine, {2, 22}) == scene.heroA.at(10, 6));
    // Its feet stand on the ground and are not cut.
    CHECK(pixelAt(*engine, {-3, 39}) == scene.heroA.at(5, 23));
    // Beside the hero, the faces show.
    CHECK(pixelAt(*engine, {-20, 20}) == scene.south.at(12, 20));
    CHECK(pixelAt(*engine, {20, 20}) == scene.east.at(20, 20));

    // The hero on the block (foot pixel (0, 0), rows −24..−1) beats the top at row −8.
    CHECK(pixelAt(*engine, {0, -8}) == scene.heroB.at(8, 16));

    // The hero behind the block at (−2, −14) (x + y = −16 as in §4.5; foot pixel (12, −8),
    // columns 4..19, rows −32..−9): the top hides its lower body at (10, −10); above the top's
    // edge it shows against the ground.
    CHECK(pixelAt(*engine, {10, -10}) == scene.top.at(42, 6));
    CHECK(pixelAt(*engine, {10, -20}) == scene.heroC.at(6, 12));

    // The hero behind the pillar: the pillar (columns 75..84) hides it where they overlap; its
    // left edge (columns 72..74) shows.
    CHECK(pixelAt(*engine, {80, 30}) == scene.pillar.at(5, 22));
    CHECK(pixelAt(*engine, {73, 30}) == scene.heroD.at(1, 10));
}

TEST_CASE("the depth buffer reconstructs the world position of every surface (§4.4)") {
    auto engine = makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, kCamera);
    const WorkedExample scene(*engine);
    REQUIRE(engine->step(1));

    const glm::ivec2 origin = engine->cameraView().origin;
    const int width = engine->lastTarget().width;
    const auto depthAt = [&](glm::ivec2 projected) {
        const glm::ivec2 p = projected - origin;
        return engine->lastTargetDepth()[std::size_t(p.y) * std::size_t(width) + std::size_t(p.x)];
    };
    const auto world = [&](glm::ivec2 projected) {
        return obskur::reconstructWorld(projected - origin, depthAt(projected), glm::vec2(origin),
                                        engine->depthRange());
    };
    constexpr float kTol = 0.02f;
    // Block top at (10, −4): centre (10.5, −3.5) is (17.75, 7.25, 16).
    const glm::vec3 top = world({10, -4});
    CHECK(std::abs(top.x - 17.75f) < kTol);
    CHECK(std::abs(top.y - 7.25f) < kTol);
    CHECK(std::abs(top.z - 16.0f) < kTol);
    // Ground at (40, 60): z = 0.
    const glm::vec3 ground = world({40, 60});
    CHECK(std::abs(ground.z) < kTol);
    CHECK(std::abs(ground.x - 80.75f) < kTol);
    // South face at (−20, 20): y = 32, moved 1/6 toward the camera by the upright's ε (n + 0.5).
    const glm::vec3 south = world({-20, 20});
    CHECK(std::abs(south.y - (32.0f + 1.0f / 6.0f)) < kTol);
    // East face at (20, 20): x = 32 + 1/6.
    const glm::vec3 east = world({20, 20});
    CHECK(std::abs(east.x - (32.0f + 1.0f / 6.0f)) < kTol);
    // Untouched pixels keep the cleared depth 1: the far end of the range.
    CHECK(depthAt({180, -40}) == 1.0f);
}

TEST_CASE("equal nearness keeps submission order; depthBias and the overlay layer read on top") {
    auto engine = makeRenderEngine(kSky);
    const Image a = makeCard(12, 12, {220, 60, 60, 255});
    const Image b = makeCard(12, 12, {60, 120, 220, 255});
    const Image spark = makeCard(8, 8, {250, 240, 120, 255});
    const Image big = makeCard(12, 12, {250, 200, 90, 255});
    const Image glow = makeCard(12, 12, {120, 250, 200, 255});
    // A wall: a south-facing upright at y = 100 for x ∈ [100, 160), z ∈ [0, 30).
    const Image wall =
        makeSurface({0, 70}, {60, 60}, obskur::southFacePlane(100.0f),
                    [](glm::vec3 w) { return within(w.x, 100, 160) && within(w.z, 0, 30); },
                    {100, 80, 70, 255});
    const auto add = [&](const Image& image) {
        const auto r = engine->atlas().add(image);
        REQUIRE(r.has_value());
        return *r;
    };
    const AtlasRegion ra = add(a), rb = add(b), rs = add(spark), rbig = add(big), rg = add(glow),
                      rw = add(wall);

    std::vector<Quad> quads;
    // Two billboards with the same x + y (equal nearness everywhere), overlapping on columns
    // 20..25 (rows 18..29).
    quads.push_back({obskur::billboardSprite({40.0f, 20.0f, 0.0f}, {6, 11}, ra), &a});
    quads.push_back({obskur::billboardSprite({43.0f, 17.0f, 0.0f}, {6, 11}, rb), &b});
    // Another pair submitted the other way round, overlapping on columns 40..45 (rows 48..59).
    quads.push_back({obskur::billboardSprite({83.0f, 37.0f, 0.0f}, {6, 11}, rb), &b});
    quads.push_back({obskur::billboardSprite({80.0f, 40.0f, 0.0f}, {6, 11}, ra), &a});
    // The wall hides what stands behind it...
    quads.push_back({obskur::southFaceSprite({0, 70}, 100.0f, rw), &wall});
    // ...a spark at x + y = 220, unless its depthBias carries it in front.
    quads.push_back({obskur::billboardSprite({130.0f, 90.0f, 0.0f}, {0, 7}, rs), &spark});
    DebugSprite biased = obskur::billboardSprite({125.0f, 95.0f, 0.0f}, {0, 7}, rs);
    biased.depthBias = 40.0f;
    quads.push_back({biased, &spark});
    // The overlay layer: tested against the wall but never writing depth, so a later overlay
    // sprite that is farther than an earlier one still draws over it.
    DebugSprite overHidden = obskur::billboardSprite({135.0f, 85.0f, 0.0f}, {0, 7}, rs);
    overHidden.layer = Layer::Overlay;
    DebugSprite overNear = obskur::billboardSprite({160.0f, 60.0f, 0.0f}, {0, 11}, rbig);
    overNear.layer = Layer::Overlay;
    DebugSprite overFar = obskur::billboardSprite({156.0f, 50.0f, 0.0f}, {0, 11}, rg);
    overFar.layer = Layer::Overlay;
    // Submitted before the wall: the overlay still draws after every opaque quad.
    quads.insert(quads.begin(), {overHidden, &spark});
    quads.push_back({overNear, &big});
    quads.push_back({overFar, &glow});
    for (const Quad& q : quads) engine->debugSprites().push_back(q.sprite);

    REQUIRE(engine->step(1));
    const Image& frame = engine->lastTarget();
    requireMatch(frame, referenceFrame(quads, {frame.width, frame.height},
                                       engine->cameraView().origin, engine->depthRange(), kSky8));
    const auto at = [&](int x, int y) { return frame.at(x, y); };

    // Ties: the later submission wins the overlap, in both orders.
    CHECK(at(22, 25) == b.at(2, 7)); // b (columns 20..31) drawn after a (14..25)
    CHECK(at(16, 25) == a.at(2, 7));
    CHECK(at(42, 55) == a.at(8, 7)); // a (columns 34..45) drawn after b (40..51)
    CHECK(at(48, 55) == b.at(8, 7));
    // depthBias: the plain spark (columns 40..47, rows 102..109) is hidden by the wall, the
    // biased one (columns 30..37) shows.
    CHECK(at(43, 105) == wall.at(43, 105 - 70));
    CHECK(at(33, 105) == spark.at(3, 105 - 102));
    // The overlay: hidden where the wall is nearer (columns 50..57)...
    CHECK(at(53, 105) == wall.at(53, 105 - 70));
    // ...and the farther, later overlay sprite (columns 106..117, rows 91..102) draws over the
    // nearer, earlier one (columns 100..111, rows 98..109), because overlay quads write no depth.
    CHECK(at(108, 100) == glow.at(2, 100 - 91));
    CHECK(at(102, 100) == big.at(2, 100 - 98));
}
