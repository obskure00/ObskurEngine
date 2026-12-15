// The universal quad and the render list (roadmap M1.4, ARCHITECTURE.md §9.2, §9.3): the GPU
// layout, sprite quads with flip bits and tints, culling, and batching in submission order.

#include "render/quad.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>

namespace {

using obskur::render::AtlasRegion;
using obskur::render::FlipX;
using obskur::render::FlipY;
using obskur::render::kTintIdentity;
using obskur::render::makeSpriteQuad;
using obskur::render::packTint;
using obskur::render::QuadInstance;
using obskur::render::RenderList;
using obskur::render::unpackTint;
using obskur::render::visibleIn;

const AtlasRegion kRegion{.page = 3, .pos = {100, 200}, .size = {24, 32}, .capacity = {24, 32}};

} // namespace

TEST_CASE("QuadInstance has the fixed, tightly packed GPU layout") {
    // The vertex attribute offsets in render/quad_batcher.cpp rely on these.
    CHECK(sizeof(QuadInstance) == 48);
    CHECK(offsetof(QuadInstance, rect) == 0);
    CHECK(offsetof(QuadInstance, uv) == 8);
    CHECK(offsetof(QuadInstance, page) == 16);
    CHECK(offsetof(QuadInstance, animFrames) == 18);
    CHECK(offsetof(QuadInstance, plane) == 20);
    CHECK(offsetof(QuadInstance, tint) == 32);
    CHECK(offsetof(QuadInstance, flags) == 36);
    CHECK(offsetof(QuadInstance, animMs) == 40);
    CHECK(offsetof(QuadInstance, palette) == 44);
}

TEST_CASE("a sprite quad copies the region one texel per pixel") {
    const QuadInstance q = makeSpriteQuad({-5, 17}, kRegion);
    CHECK(q.rect[0] == -5);
    CHECK(q.rect[1] == 17);
    CHECK(q.rect[2] == 24);
    CHECK(q.rect[3] == 32);
    CHECK(q.uv[0] == 100);
    CHECK(q.uv[1] == 200);
    CHECK(obskur::render::uvSize(q) == glm::ivec2(24, 32));
    CHECK(q.page == 3);
    CHECK(q.animFrames == 1);
    CHECK(q.tint == kTintIdentity);
    CHECK_FALSE(obskur::render::flippedX(q));
    CHECK_FALSE(obskur::render::flippedY(q));
}

TEST_CASE("flip bits live in bit 15 of the uv size and leave the size intact") {
    const QuadInstance x = makeSpriteQuad({0, 0}, kRegion, FlipX);
    CHECK(obskur::render::flippedX(x));
    CHECK_FALSE(obskur::render::flippedY(x));
    CHECK(x.uv[2] == (24 | 0x8000));
    const QuadInstance xy = makeSpriteQuad({0, 0}, kRegion, FlipX | FlipY);
    CHECK(obskur::render::flippedX(xy));
    CHECK(obskur::render::flippedY(xy));
    CHECK(obskur::render::uvSize(xy) == glm::ivec2(24, 32));
    // The largest atlas region (a full 2048 page) still fits under the flip bit.
    const AtlasRegion page{
        .page = 0, .pos = {0, 0}, .size = {2048, 2048}, .capacity = {2048, 2048}};
    CHECK(obskur::render::uvSize(makeSpriteQuad({0, 0}, page, FlipY)) == glm::ivec2(2048, 2048));
}

TEST_CASE("tints pack RGBA with red in the low byte") {
    CHECK(packTint({255, 255, 255, 255}) == kTintIdentity);
    CHECK(packTint({0x11, 0x22, 0x33, 0x44}) == 0x44332211u);
    CHECK(unpackTint(0x44332211u) == glm::u8vec4(0x11, 0x22, 0x33, 0x44));
    // In memory the bytes read R, G, B, A, which the vertex attribute normalises to a vec4.
    const QuadInstance q = makeSpriteQuad({0, 0}, kRegion, 0, packTint({1, 2, 3, 4}));
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&q.tint);
    CHECK(bytes[0] == 1);
    CHECK(bytes[1] == 2);
    CHECK(bytes[2] == 3);
    CHECK(bytes[3] == 4);
}

TEST_CASE("visibleIn culls rectangles entirely outside the target") {
    const glm::ivec2 target{640, 360};
    CHECK(visibleIn({0, 0}, {16, 16}, target));
    CHECK(visibleIn({-15, -15}, {16, 16}, target)); // one pixel in the top-left corner
    CHECK(visibleIn({639, 359}, {16, 16}, target)); // one pixel in the bottom-right corner
    CHECK_FALSE(visibleIn({-16, 0}, {16, 16}, target));
    CHECK_FALSE(visibleIn({0, -16}, {16, 16}, target));
    CHECK_FALSE(visibleIn({640, 0}, {16, 16}, target));
    CHECK_FALSE(visibleIn({0, 360}, {16, 16}, target));
    CHECK_FALSE(visibleIn({100, 100}, {0, 16}, target));
    CHECK_FALSE(visibleIn({100000, 5}, {16, 16}, target)); // would overflow the int16 rect
}

TEST_CASE("the render list batches consecutive quads by texture in submission order") {
    RenderList list;
    CHECK(list.empty());
    CHECK(list.batches().empty());

    // Pages do not split batches: they are texture-array layers read per instance.
    for (std::uint16_t page = 0; page < 5; ++page) {
        AtlasRegion r = kRegion;
        r.page = page;
        list.add(makeSpriteQuad({page, 0}, r), 0);
    }
    list.add(makeSpriteQuad({50, 0}, kRegion), 1);
    list.add(makeSpriteQuad({51, 0}, kRegion), 1);
    list.add(makeSpriteQuad({52, 0}, kRegion), 0);

    REQUIRE(list.quads().size() == 8);
    REQUIRE(list.batches().size() == 3);
    CHECK(list.batches()[0].texture == 0);
    CHECK(list.batches()[0].first == 0);
    CHECK(list.batches()[0].count == 5);
    CHECK(list.batches()[1].texture == 1);
    CHECK(list.batches()[1].first == 5);
    CHECK(list.batches()[1].count == 2);
    CHECK(list.batches()[2].texture == 0);
    CHECK(list.batches()[2].first == 7);
    CHECK(list.batches()[2].count == 1);
    for (std::size_t i = 0; i < 5; ++i) CHECK(list.quads()[i].page == i); // order kept
}

TEST_CASE("the render list drops empty quads and keeps its storage across frames") {
    RenderList list;
    AtlasRegion empty = kRegion;
    empty.size = {0, 8};
    list.add(makeSpriteQuad({0, 0}, empty));
    CHECK(list.empty());
    CHECK(list.batches().empty());

    for (int i = 0; i < 10000; ++i) list.add(makeSpriteQuad({i % 600, i % 300}, kRegion));
    REQUIRE(list.batches().size() == 1);
    CHECK(list.batches()[0].count == 10000);
    const std::size_t capacity = list.capacity();
    CHECK(capacity >= 10000);

    list.clear();
    CHECK(list.empty());
    CHECK(list.batches().empty());
    CHECK(list.capacity() == capacity); // grow-only: the next frame allocates nothing
    for (int i = 0; i < 10000; ++i) list.add(makeSpriteQuad({0, 0}, kRegion));
    CHECK(list.capacity() == capacity);
}

TEST_CASE("setNearness stores the plane with ε for uprights and depthBias, and the kind") {
    using obskur::render::Layer;
    using obskur::render::SurfaceKind;
    QuadInstance q = makeSpriteQuad({0, 0}, kRegion);
    q.flags = 0xF0u; // other flag bits survive
    obskur::render::setNearness(q, obskur::billboardPlane(40.0f, 40.0f), SurfaceKind::Upright);
    CHECK(obskur::render::surfaceKind(q) == SurfaceKind::Upright);
    CHECK(obskur::render::nearnessPlane(q) == obskur::NearnessPlane{0.0f, -1.0f, 120.5f});
    CHECK((q.flags & 0xF0u) == 0xF0u);

    obskur::render::setNearness(q, obskur::flatPlane(16.0f), SurfaceKind::Flat, 3.0f);
    CHECK(obskur::render::surfaceKind(q) == SurfaceKind::Flat);
    CHECK(obskur::render::nearnessPlane(q) == obskur::NearnessPlane{0.0f, 2.0f, 51.0f});

    const obskur::NearnessPlane ramp{0.0f, 1.0f / 3.0f, 40.0f};
    obskur::render::setNearness(q, ramp, SurfaceKind::Plane, -2.0f);
    CHECK(obskur::render::surfaceKind(q) == SurfaceKind::Plane);
    CHECK(obskur::render::nearnessPlane(q) == ramp.biased(-2.0f));
}

TEST_CASE("a billboard's pivot texel stands just above its snapped foot point") {
    using obskur::render::billboardSpritePos;
    // The devart character (16×24, pivot (8, 23)) at foot (40, 40, 0), foot pixel (0, 40): rows
    // 16..39, so its bottom row lies above the foot row 40 and the floor never cuts it (§4.5).
    CHECK(billboardSpritePos({40.0f, 40.0f, 0.0f}, {8, 23}) == glm::ivec2(-8, 16));
    // On the block of the worked example: foot pixel (0, 0).
    CHECK(billboardSpritePos({16.0f, 16.0f, 16.0f}, {8, 23}) == glm::ivec2(-8, -24));
    // Snapping rounds each screen coordinate once: (6, 1.8) → (6, 2).
    CHECK(billboardSpritePos({10.4f, 4.4f, 5.6f}, {0, 0}) == glm::ivec2(6, 1));
}

TEST_CASE("the render list keeps opaque and overlay quads in separate buckets") {
    using obskur::render::Layer;
    RenderList list;
    list.add(makeSpriteQuad({0, 0}, kRegion), 0, Layer::Overlay);
    list.add(makeSpriteQuad({1, 0}, kRegion), 0);
    list.add(makeSpriteQuad({2, 0}, kRegion), 1);
    list.add(makeSpriteQuad({3, 0}, kRegion), 0, Layer::Overlay);
    CHECK(list.size() == 4);
    REQUIRE(list.quads(Layer::Opaque).size() == 2);
    REQUIRE(list.quads(Layer::Overlay).size() == 2);
    CHECK(list.quads()[0].rect[0] == 1);
    CHECK(list.quads(Layer::Overlay)[1].rect[0] == 3);
    REQUIRE(list.batches(Layer::Opaque).size() == 2);
    REQUIRE(list.batches(Layer::Overlay).size() == 1);
    CHECK(list.batches(Layer::Overlay)[0].first == 0);
    CHECK(list.batches(Layer::Overlay)[0].count == 2);
    list.clear();
    CHECK(list.empty());
    CHECK(list.batches(Layer::Overlay).empty());
}
