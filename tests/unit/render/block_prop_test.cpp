// Block props (roadmap M2.4, ARCHITECTURE.md §4.6): the image of a w × d × h box splits into its
// top, south and east surfaces by the world point each texel shows.

#include "render/block_prop.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints glm vectors through operator<< (MSVC needs it)

using obskur::assets::Image;
using obskur::render::blockPropSurfaceAt;
using obskur::render::BlockSurface;

TEST_CASE("a block prop's image is (w + d) × ((w + d)/2 + h)") {
    CHECK(obskur::render::blockPropImageSize({24, 16, 12}) == glm::ivec2(40, 32));
    CHECK(obskur::render::blockPropImageSize({16, 16, 16}) == glm::ivec2(32, 32));
}

TEST_CASE("texels are assigned to the top, the south face, the east face or nothing") {
    const glm::ivec3 box{24, 16, 12}; // top vertex at column 16
    // Just below the top vertex: top.
    CHECK(blockPropSurfaceAt(box, {16, 0}) == BlockSurface::Top);
    // The image's top-left and top-right corners are outside the box.
    CHECK(blockPropSurfaceAt(box, {0, 0}) == BlockSurface::None);
    CHECK(blockPropSurfaceAt(box, {39, 0}) == BlockSurface::None);
    // The west vertex (row 8) and below: the south face runs from column 0 to the south vertex
    // at column 24, the east face from there to column 39.
    CHECK(blockPropSurfaceAt(box, {0, 12}) == BlockSurface::South);
    CHECK(blockPropSurfaceAt(box, {23, 25}) == BlockSurface::South);
    CHECK(blockPropSurfaceAt(box, {24, 25}) == BlockSurface::East);
    CHECK(blockPropSurfaceAt(box, {39, 16}) == BlockSurface::East);
    // The bottom corners are outside.
    CHECK(blockPropSurfaceAt(box, {0, 31}) == BlockSurface::None);
    CHECK(blockPropSurfaceAt(box, {39, 31}) == BlockSurface::None);

    // Areas: each surface covers as many texels as its world area (the projection keeps area).
    int count[4] = {0, 0, 0, 0};
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 40; ++x) ++count[static_cast<int>(blockPropSurfaceAt(box, {x, y}))];
    }
    CHECK(count[0] == 24 * 16);
    CHECK(count[1] == 24 * 12);
    CHECK(count[2] == 16 * 12);
}

TEST_CASE("splitBlockProp keeps each texel in exactly one surface image") {
    const glm::ivec3 box{16, 16, 16};
    Image image(32, 32);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            image.set(x, y, {std::uint8_t(x * 8), std::uint8_t(y * 8), 100, 255});
        }
    }
    const auto parts = obskur::render::splitBlockProp(image, box);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            const BlockSurface s = blockPropSurfaceAt(box, {x, y});
            for (int i = 0; i < 3; ++i) {
                const bool mine = static_cast<int>(s) == i;
                CHECK(parts[static_cast<std::size_t>(i)].at(x, y) ==
                      (mine ? image.at(x, y) : glm::u8vec4(0, 0, 0, 0)));
            }
        }
    }
}
