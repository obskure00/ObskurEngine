// Depth in the sprite pipeline (roadmap M2.2, ARCHITECTURE.md §4.3–4.7): the §4.5 worked
// example as a golden built from hand-placed quads (hero vs cliff face, hero on the upper level,
// hero behind the pillar), submitted in an order painter's algorithm would get wrong; a CPU
// depth-buffer reference; reconstruction from the depth buffer; stable tie order; depthBias and
// the overlay layer.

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
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::DepthRange;
using obskur::Engine;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::render::Layer;
using obskur::render::SurfaceKind;
using obskur::test::makeRenderEngine;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::vec2 kCamera{-24.0f, -24.0f};
constexpr glm::ivec2 kPivot{8, 23}; // the devart character's pivot: bottom row, centre

// A surface image: a base colour with a 4 px checker and a darker border, so a one-pixel shift
// or a wrong winner shows up.
Image makeSurface(int w, int h, glm::u8vec4 base) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            glm::u8vec4 c = base;
            const bool border = x == 0 || y == 0 || x == w - 1 || y == h - 1;
            const int shade = border ? -40 : (((x / 4) + (y / 4)) % 2 == 0 ? 0 : -16);
            for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
            image.set(x, y, c);
        }
    }
    return image;
}

// A 16×24 character silhouette: transparent corners above the shoulders and between the feet.
Image makeHero(glm::u8vec4 base) {
    Image image = makeSurface(16, 24, base);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool head = y < 8 && (x < 4 || x > 11);
            const bool gap = y > 19 && x > 6 && x < 9;
            if (head || gap) image.set(x, y, {0, 0, 0, 0});
        }
    }
    return image;
}

struct Quad {
    DebugSprite sprite;
    const Image* image;
};

// The CPU reference: quads in submission order, opaque layer first, with a 24-bit depth buffer
// cleared to 1, the test GL_LEQUAL, and depth written by opaque quads only. Depth is the quad's
// plane (with ε and depthBias) at the pixel centre, as the fragment shader computes it.
Image referenceFrame(const std::vector<Quad>& quads, glm::ivec2 size, glm::ivec2 origin,
                     const DepthRange& range, glm::u8vec4 clear) {
    Image frame(size.x, size.y, clear);
    std::vector<std::uint32_t> depth(std::size_t(size.x) * std::size_t(size.y), 0xFFFFFFu);
    for (Layer layer : {Layer::Opaque, Layer::Overlay}) {
        for (const Quad& q : quads) {
            const DebugSprite& s = q.sprite;
            if (s.layer != layer) continue;
            obskur::render::QuadInstance instance{};
            obskur::render::setNearness(instance, s.plane, s.kind, s.depthBias);
            const obskur::NearnessPlane plane = obskur::render::nearnessPlane(instance);
            for (int y = 0; y < q.image->height; ++y) {
                for (int x = 0; x < q.image->width; ++x) {
                    const glm::ivec2 p = s.pos - origin + glm::ivec2(x, y);
                    if (p.x < 0 || p.y < 0 || p.x >= size.x || p.y >= size.y) continue;
                    const glm::u8vec4 t = q.image->at(x, y);
                    if (t.a == 0) continue;
                    const glm::vec2 centre = glm::vec2(origin + p) + 0.5f;
                    const float d =
                        std::clamp(obskur::depthFromNearness(plane.at(centre), range), 0.0f, 1.0f);
                    const auto stored = std::uint32_t(std::lround(double(d) * 16777215.0));
                    std::uint32_t& z =
                        depth[std::size_t(p.y) * std::size_t(size.x) + std::size_t(p.x)];
                    if (stored > z) continue;
                    if (layer == Layer::Opaque) z = stored;
                    frame.set(p.x, p.y, t);
                }
            }
        }
    }
    return frame;
}

void requireMatch(const Image& actual, const Image& expected) {
    const auto diff = obskur::test::compareImages(actual, expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, actual, expected, 0));
}

// The §4.5 scene. T = 16; the upper level covers y ∈ [0, 32) at z = 16, its face stands at
// y = 32, the ground at z = 0 lies below.
struct WorkedExample {
    Image ground = makeSurface(192, 112, {70, 120, 60, 255});
    Image top = makeSurface(128, 32, {150, 140, 110, 255});
    Image face = makeSurface(128, 16, {100, 80, 70, 255});
    Image heroA = makeHero({220, 60, 60, 255});  // on the ground in front of the face
    Image heroB = makeHero({60, 120, 220, 255}); // on the upper level
    Image heroC = makeHero({230, 200, 60, 255}); // behind the pillar
    Image pillar = makeSurface(10, 40, {180, 180, 190, 255});
    std::vector<Quad> quads;

    explicit WorkedExample(Engine& engine) {
        const auto add = [&](const Image& image) {
            const auto r = engine.atlas().add(image);
            REQUIRE(r.has_value());
            return *r;
        };
        const AtlasRegion rGround = add(ground), rTop = add(top), rFace = add(face);
        const AtlasRegion rA = add(heroA), rB = add(heroB), rC = add(heroC), rPillar = add(pillar);

        // Submitted far-from-sorted: characters first and the ground last, and the pillar before
        // the hero behind it. Painter's order would bury every hero; depth must not.
        DebugSprite pillarSprite = obskur::uprightSprite({150.0f, 50.0f, 0.0f}, {5, 39}, rPillar);
        quads.push_back({pillarSprite, &pillar});
        quads.push_back({obskur::uprightSprite({150.0f, 45.0f, 0.0f}, kPivot, rC), &heroC});
        quads.push_back({obskur::uprightSprite({40.0f, 40.0f, 0.0f}, kPivot, rA), &heroA});
        quads.push_back({obskur::uprightSprite({88.0f, 20.0f, 16.0f}, kPivot, rB), &heroB});
        // The cliff face: upright at y0 = 32, from z = 16 (row 16) down to z = 0 (row 32).
        quads.push_back({{.pos = {0, 16},
                          .region = rFace,
                          .plane = obskur::uprightPlane(32.0f),
                          .kind = SurfaceKind::Upright},
                         &face});
        quads.push_back({obskur::flatSprite({0.0f, 0.0f, 16.0f}, rTop), &top});
        quads.push_back({obskur::flatSprite({0.0f, 0.0f, 0.0f}, rGround), &ground});
        for (const Quad& q : quads) engine.debugSprites().push_back(q.sprite);
    }
};

glm::u8vec4 pixelAtWorld(const Engine& engine, glm::ivec2 projected) {
    const glm::ivec2 p = projected - engine.cameraView().origin;
    return engine.lastTarget().at(p.x, p.y);
}

} // namespace

TEST_CASE("golden: the §4.5 worked example resolves by depth, whatever the submission order") {
    auto engine = makeRenderEngine(kSky);
    engine->camera().position = kCamera;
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
                                       engine->cameraView().origin, engine->depthRange(),
                                       {28, 23, 41, 255}));

    // Hero on the ground at y0 = 40 vs the cliff face: at row 20 the hero (60) beats the face
    // (44). The hero's column 40 (texel 8) at row 20 (texel 4 of 24, rows 16..39) is the hero.
    CHECK(pixelAtWorld(*engine, {40, 20}) == scene.heroA.at(8, 4));
    // Its feet (texel row 23, on row 39) stand on the ground and are not cut.
    CHECK(pixelAtWorld(*engine, {37, 39}) == scene.heroA.at(5, 23));
    // Next to the hero, row 20 is the face (texel row 4 of the face at rows 16..31).
    CHECK(pixelAtWorld(*engine, {20, 20}) == scene.face.at(20, 4));

    // Hero on the upper level at (20, 16): 40 − sy beats the cliff top (sy + 32) at row 0. Its
    // rows are −20..3, so row 0 is texel row 20; column 90 is texel 10.
    CHECK(pixelAtWorld(*engine, {90, 0}) == scene.heroB.at(10, 20));
    // The cliff top is drawn right below its feet (row 4).
    CHECK(pixelAtWorld(*engine, {90, 4}) == scene.top.at(90, 4 + 16));

    // Hero at y0 = 45 behind the pillar at y0 = 50: 100 − sy beats 90 − sy wherever they
    // overlap. The pillar covers columns 145..154, the hero 142..157 and rows 21..44.
    CHECK(pixelAtWorld(*engine, {150, 30}) == scene.pillar.at(5, 30 - 10));
    CHECK(pixelAtWorld(*engine, {143, 30}) == scene.heroC.at(1, 30 - 21));
    CHECK(pixelAtWorld(*engine, {156, 30}) == scene.heroC.at(14, 30 - 21));
}

TEST_CASE("the depth buffer reconstructs the world position of every surface (§4.4)") {
    auto engine = makeRenderEngine(kSky);
    engine->camera().position = kCamera;
    const WorkedExample scene(*engine);
    REQUIRE(engine->step(1));

    const glm::ivec2 origin = engine->cameraView().origin;
    const int width = engine->lastTarget().width;
    const auto world = [&](glm::ivec2 projected) {
        const glm::ivec2 p = projected - origin;
        const float d =
            engine->lastTargetDepth()[std::size_t(p.y) * std::size_t(width) + std::size_t(p.x)];
        return obskur::reconstructWorld(p, d, glm::vec2(origin), engine->depthRange());
    };
    constexpr float kTol = 0.01f;
    // Cliff top: z = 16 (flat surfaces have no bias).
    const glm::vec3 top = world({100, 8});
    CHECK(top.x == doctest::Approx(100.5f));
    CHECK(top.z == doctest::Approx(16.0f).epsilon(kTol));
    CHECK(top.y == doctest::Approx(8.5f + 16.0f).epsilon(kTol));
    // Ground: z = 0.
    const glm::vec3 ground = world({100, 60});
    CHECK(std::abs(ground.z) < kTol);
    CHECK(ground.y == doctest::Approx(60.5f).epsilon(kTol));
    // Cliff face: y = 32 plus half the ε bias (an upright's ε moves it 0.25 toward the camera).
    const glm::vec3 face = world({100, 24});
    CHECK(face.y == doctest::Approx(32.25f).epsilon(kTol));
    CHECK(face.z == doctest::Approx(32.25f - 24.5f).epsilon(kTol));
    // Untouched pixels keep the cleared depth 1: the far end of the range.
    const glm::ivec2 sky = glm::ivec2(280, 140) - origin;
    CHECK(engine->lastTargetDepth()[std::size_t(sky.y) * std::size_t(width) + std::size_t(sky.x)] ==
          1.0f);
}

TEST_CASE("equal nearness keeps submission order; depthBias and the overlay layer read on top") {
    auto engine = makeRenderEngine(kSky);
    const Image a = makeSurface(12, 12, {220, 60, 60, 255});
    const Image b = makeSurface(12, 12, {60, 120, 220, 255});
    const Image wall = makeSurface(60, 30, {100, 80, 70, 255});
    const Image spark = makeSurface(8, 8, {250, 240, 120, 255});
    const Image glow = makeSurface(8, 8, {120, 250, 200, 255});
    const auto ra = engine->atlas().add(a), rb = engine->atlas().add(b);
    const auto rw = engine->atlas().add(wall), rs = engine->atlas().add(spark);
    const auto rg = engine->atlas().add(glow);
    REQUIRE((ra && rb && rw && rs && rg));

    std::vector<Quad> quads;
    // Two uprights with the same foot row, overlapping: equal nearness everywhere.
    quads.push_back({obskur::uprightSprite({20.0f, 40.0f, 0.0f}, {6, 11}, *ra), &a});
    quads.push_back({obskur::uprightSprite({26.0f, 40.0f, 0.0f}, {6, 11}, *rb), &b});
    // The same pair submitted the other way round.
    quads.push_back({obskur::uprightSprite({66.0f, 40.0f, 0.0f}, {6, 11}, *rb), &b});
    quads.push_back({obskur::uprightSprite({60.0f, 40.0f, 0.0f}, {6, 11}, *ra), &a});
    // A wall at y0 = 100 hides what stands behind it...
    quads.push_back({obskur::uprightSprite({130.0f, 100.0f, 0.0f}, {0, 29}, *rw), &wall});
    // ...a sprite at y0 = 90, unless its depthBias carries it in front (2·10 + margin)...
    quads.push_back({obskur::uprightSprite({135.0f, 90.0f, 0.0f}, {0, 7}, *rs), &spark});
    DebugSprite biased = obskur::uprightSprite({150.0f, 90.0f, 0.0f}, {0, 7}, *rs);
    biased.depthBias = 21.0f;
    quads.push_back({biased, &spark});
    // ...and the overlay layer: tested against the wall but never writing depth, so a later
    // overlay sprite that is farther than an earlier one still draws over it.
    DebugSprite overHidden = obskur::uprightSprite({165.0f, 90.0f, 0.0f}, {0, 7}, *rs);
    overHidden.layer = Layer::Overlay;
    DebugSprite overNear = obskur::uprightSprite({175.0f, 110.0f, 0.0f}, {0, 7}, *rs);
    overNear.layer = Layer::Overlay;
    DebugSprite overFar = obskur::uprightSprite({179.0f, 105.0f, 0.0f}, {0, 7}, *rg);
    overFar.layer = Layer::Overlay;
    // Submitted before the wall: the overlay still draws after every opaque quad.
    quads.insert(quads.begin(), {overHidden, &spark});
    quads.push_back({overNear, &spark});
    quads.push_back({overFar, &glow});
    for (const Quad& q : quads) engine->debugSprites().push_back(q.sprite);

    REQUIRE(engine->step(1));
    const Image& frame = engine->lastTarget();
    requireMatch(frame,
                 referenceFrame(quads, {frame.width, frame.height}, engine->cameraView().origin,
                                engine->depthRange(), {28, 23, 41, 255}));
    const auto at = [&](int x, int y) { return frame.at(x, y); };

    // Ties: the later submission wins the overlap, in both orders.
    CHECK(at(22, 34) == b.at(2, 34 - 28)); // b (x 20..31) drawn after a (x 14..25)
    CHECK(at(62, 34) == a.at(8, 34 - 28)); // a (x 54..65) drawn after b (x 60..71)
    CHECK(at(70, 34) == b.at(10, 34 - 28));
    // depthBias: the plain sprite is hidden by the wall, the biased one shows.
    CHECK(at(137, 85) == wall.at(7, 85 - 70));
    CHECK(at(152, 85) == spark.at(2, 85 - 82));
    // The overlay: hidden where the wall is nearer...
    CHECK(at(167, 85) == wall.at(37, 85 - 70));
    // ...and the farther, later overlay sprite draws over the nearer, earlier one, because
    // overlay quads write no depth.
    CHECK(at(180, 103) == glow.at(1, 103 - 97));
    CHECK(at(176, 103) == spark.at(1, 103 - 102));
}
