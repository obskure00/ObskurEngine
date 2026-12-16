#include "core/projection.hpp"
#include "render/pick.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using namespace obskur::render;

namespace {

// A 16 × 16 atlas page whose texels are opaque except the region's hole column x = 2.
bool opaqueTexel(int page, glm::ivec2 texel) {
    if (page != 0) return false;
    return texel.x != 2 && texel.x != 22;
}

// A 6 × 8 sprite at pos whose foot (pivot at its bottom row) stands on foot.
PickEntry sprite(std::uint32_t entity, glm::ivec2 pos, glm::vec3 foot, glm::ivec2 uv,
                 std::uint8_t flip = FlipNone, Layer layer = Layer::Opaque) {
    const AtlasRegion region{.page = 0, .pos = uv, .size = {6, 8}, .capacity = {6, 8}};
    QuadInstance q = makeSpriteQuad(pos, region, flip);
    setNearness(q, billboardPlaneAtFoot(foot), SurfaceKind::Upright);
    return {.quad = q, .entity = entity, .layer = layer};
}

} // namespace

TEST_CASE("picking takes the nearest sprite whose texel is opaque") {
    // Entity 1 stands behind entity 2 (smaller x + y); their quads overlap at x 13..15.
    const std::vector<PickEntry> entries = {
        sprite(1, {10, 10}, {0.0f, 0.0f, 0.0f}, {0, 0}),
        sprite(2, {13, 10}, {8.0f, 8.0f, 0.0f}, {20, 0}),
    };
    const glm::ivec2 origin{0, 0};
    // Only entity 1 covers x = 11.
    auto p = pickSprite(entries, {11, 12}, origin, opaqueTexel);
    REQUIRE(p);
    CHECK(p->entity == 1);
    CHECK(p->texel == glm::ivec2(1, 2));
    // Both cover x = 14: the nearer one wins, whatever the order of the entries.
    p = pickSprite(entries, {14, 12}, origin, opaqueTexel);
    REQUIRE(p);
    CHECK(p->entity == 2);
    const std::vector<PickEntry> reversed = {entries[1], entries[0]};
    CHECK(pickSprite(reversed, {14, 12}, origin, opaqueTexel)->entity == 2);
    // Entity 2's hole (its texel column 2, atlas x 22) at x = 15 shows entity 1 behind it.
    p = pickSprite(entries, {15, 12}, origin, opaqueTexel);
    REQUIRE(p);
    CHECK(p->entity == 1);
    CHECK(p->texel == glm::ivec2(5, 2));
    // Entity 1's own hole at x = 12, with nothing behind: no pick.
    CHECK_FALSE(pickSprite(entries, {12, 12}, origin, opaqueTexel));
    // Outside both.
    CHECK_FALSE(pickSprite(entries, {30, 12}, origin, opaqueTexel));
    CHECK_FALSE(pickSprite(entries, {11, 18}, origin, opaqueTexel));
}

TEST_CASE("picking undoes flips, ignores reflections and lets the overlay win ties") {
    // Flipped, the hole at texel column 2 shows at local x = 3.
    std::vector<PickEntry> entries = {sprite(5, {0, 0}, {0.0f, 0.0f, 0.0f}, {0, 0}, FlipX)};
    CHECK_FALSE(pickSprite(entries, {3, 1}, {0, 0}, opaqueTexel));
    REQUIRE(pickSprite(entries, {2, 1}, {0, 0}, opaqueTexel));
    CHECK(quadTexelAt(entries[0].quad, {0, 0}) == glm::ivec2(5, 0));

    entries.push_back(sprite(6, {0, 0}, {20.0f, 20.0f, 0.0f}, {0, 0}, FlipNone, Layer::Reflection));
    CHECK(pickSprite(entries, {0, 1}, {0, 0}, opaqueTexel)->entity == 5);

    // Equal nearness: the overlay quad wins even when it comes first.
    const std::vector<PickEntry> tie = {
        sprite(7, {0, 0}, {0.0f, 0.0f, 0.0f}, {0, 0}, FlipNone, Layer::Overlay),
        sprite(8, {0, 0}, {0.0f, 0.0f, 0.0f}, {0, 0}),
    };
    CHECK(pickSprite(tie, {0, 1}, {0, 0}, opaqueTexel)->entity == 7);
    // Without an overlay, the later entry wins, as in drawing.
    const std::vector<PickEntry> plain = {sprite(9, {0, 0}, {0.0f, 0.0f, 0.0f}, {0, 0}),
                                          sprite(8, {0, 0}, {0.0f, 0.0f, 0.0f}, {0, 0})};
    CHECK(pickSprite(plain, {0, 1}, {0, 0}, opaqueTexel)->entity == 8);
}

TEST_CASE("picking evaluates nearness in projected world pixels") {
    // The same two sprites seen from a camera at origin (100, 50): quads shift, the result not.
    const glm::ivec2 origin{100, 50};
    const glm::vec3 shift{0.0f, 0.0f, 0.0f};
    const std::vector<PickEntry> entries = {
        sprite(1, {10, 10}, glm::vec3{0.0f, 0.0f, 0.0f} + shift, {0, 0}),
        sprite(2, {13, 10}, glm::vec3{8.0f, 8.0f, 0.0f} + shift, {20, 0}),
    };
    CHECK(pickSprite(entries, {14, 12}, origin, opaqueTexel)->entity == 2);
}
