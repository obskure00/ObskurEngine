// The shadow heightfield (roadmap M6.3, ARCHITECTURE.md §9.8): terrain columns rasterised from
// the map (again only around a changed cell) and occluder footprints stamped each frame, shown
// by the heightfield debug view.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/gbuffer.hpp"
#include "render/heightfield.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_walls.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {

using obskur::render::kHeightfieldEmpty;
using obskur::render::kHeightfieldTexel;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

// The texel under a world point.
glm::vec2 heightAt(const obskur::render::TerrainHeights& h, glm::vec2 world) {
    const glm::ivec2 t = glm::ivec2(world / kHeightfieldTexel);
    return h.at(t.x, t.y);
}

} // namespace

TEST_CASE("dense terrain shadows match ground queries after edits on stacked and odd grids") {
    using namespace obskur;
    for (const int t : {1, 5, 16, 64}) {
        world::TileMap map({.tileSize = t, .size = {4, 3}, .floors = 2});
        map.fillLevel({0, 0}, map.size(), world::kHole, 1);
        map.setLevel({1, 0}, world::kHole);
        map.setLevel({2, 1}, 3, 1);
        map.setShape({1, 1}, world::CellShape::RampE);
        map.setShape({3, 0}, world::CellShape::StairsS);
        auto h = render::rasterizeTerrain(map);
        const auto verify = [&] {
            for (int y = 0; y < h.size.y; ++y) {
                for (int x = 0; x < h.size.x; ++x) {
                    const auto p = (glm::vec2(x, y) + 0.5f) * kHeightfieldTexel;
                    const auto z = world::groundZ(map, p, 1.0e6f);
                    const glm::vec2 expected =
                        z ? glm::vec2(*z, -kHeightfieldEmpty) : glm::vec2(kHeightfieldEmpty);
                    REQUIRE(h.at(x, y) == expected);
                }
            }
        };
        verify();
        map.setShape({2, 1}, world::CellShape::RampW, 1);
        map.setShape({1, 1}, world::CellShape::Full);
        render::rasterizeTerrainCells(map, {1, 1}, {2, 1}, h);
        verify();
    }
}

TEST_CASE("terrain columns are rasterised from the map, and again only around a changed cell") {
    obskur::world::TileMap map({.size = {8, 8}});
    map.fillLevel({2, 1}, {4, 3}, 1); // a plateau 16 high over x 32..96, y 16..64
    const obskur::render::TerrainHeights h = obskur::render::rasterizeTerrain(map);
    CHECK(h.size == glm::ivec2(64, 64)); // 128 units at 2 per texel
    CHECK(heightAt(h, {40.0f, 20.0f}) == glm::vec2(16.0f, -kHeightfieldEmpty));
    CHECK(heightAt(h, {8.0f, 100.0f}) == glm::vec2(0.0f, -kHeightfieldEmpty));

    // A cell raised to level 2 rewrites its texels (and its neighbours') only.
    obskur::render::TerrainHeights changed = h;
    map.setLevel({6, 6}, 2);
    const glm::ivec4 r = obskur::render::rasterizeTerrainCells(map, {5, 5}, {7, 7}, changed);
    CHECK(r == glm::ivec4(40, 40, 24, 24));
    CHECK(heightAt(changed, {104.0f, 104.0f}).x == 32.0f);
    CHECK(heightAt(changed, {40.0f, 20.0f}) == heightAt(h, {40.0f, 20.0f}));
    CHECK(changed.texels.size() == h.texels.size());
}

TEST_CASE("golden: the heightfield view with terrain, a tree and a crate") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    using obskur::scene::Occluder;
    using obskur::scene::OccluderShape;
    // A tree: a thin trunk from the ground and a wide canopy above it.
    const entt::entity trunk = scene.spawn({24.0f, 40.0f, 0.0f});
    reg.emplace<Occluder>(trunk, Occluder{.radius = 2.0f, .top = 20.0f});
    const entt::entity canopy = scene.spawn({24.0f, 40.0f, 0.0f});
    reg.emplace<Occluder>(canopy, Occluder{.radius = 9.0f, .bottom = 14.0f, .top = 30.0f});
    // A crate on the ground and one on the plateau.
    const entt::entity crate = scene.spawn({112.0f, 100.0f, 0.0f});
    reg.emplace<Occluder>(
        crate, Occluder{.shape = OccluderShape::Box, .halfExtents = {6.0f, 4.0f}, .top = 10.0f});
    const entt::entity high = scene.spawn({72.0f, 32.0f, 16.0f});
    reg.emplace<Occluder>(
        high, Occluder{.shape = OccluderShape::Box, .halfExtents = {4.0f, 4.0f}, .top = 10.0f});
    engine->setDebugView(obskur::render::DebugView::Heightfield);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().occluders == 4);
    const auto golden = obskur::test::checkGolden("heightfield_view", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);

    // The view shows texel t of the heightfield at pixel t − (256 − target) / 2.
    const obskur::render::Heightfield& hf = engine->heightfield();
    const glm::ivec2 target =
        engine->lastTarget().width > 0
            ? glm::ivec2(engine->lastTarget().width, engine->lastTarget().height)
            : glm::ivec2(0);
    const auto pixelOf = [&](glm::vec2 world) {
        const glm::ivec2 t = glm::ivec2(glm::floor((world - hf.origin()) / kHeightfieldTexel));
        return t - (glm::ivec2(obskur::render::kHeightfieldSize) - target) / 2;
    };
    const auto colourAt = [&](glm::vec2 world) {
        const glm::ivec2 p = pixelOf(world);
        REQUIRE(p.x >= 0);
        REQUIRE(p.y >= 0);
        REQUIRE(p.x < target.x);
        REQUIRE(p.y < target.y);
        return engine->lastTarget().at(p.x, p.y);
    };
    const glm::u8vec4 black{0, 0, 0, 255};
    // Ground, plateau, the crates on them, the canopy's rim and trunk differ from each other;
    // outside the map is empty.
    const glm::u8vec4 ground = colourAt({8.0f, 100.0f});
    const glm::u8vec4 plateau = colourAt({48.0f, 56.0f});
    CHECK(ground != black);
    CHECK(plateau != ground);
    CHECK(colourAt({112.0f, 100.0f}) != ground);  // the crate, 10 high
    CHECK(colourAt({72.0f, 32.0f}) != plateau);   // the crate on the plateau, 26
    CHECK(colourAt({24.0f + 7.0f, 40.0f}) != ground); // the canopy's rim floats
    CHECK(colourAt({-20.0f, 60.0f}) == black);    // off the map
}
