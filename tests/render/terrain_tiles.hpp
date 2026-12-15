#pragma once

// The code-built tiles of the M2 terrain tests (tests/render/terrain_test.cpp): 32×16 tops and
// 16×24 cliff faces with a pattern per tile, so a wrong tile, a shift or a wrong winner shows.
// tests/fixtures/tiled/make_tiled.py paints the same pixels for the Tiled fixtures.

#include "render_fixture.hpp"

#include "render/atlas.hpp"
#include "sim/assets/image.hpp"
#include "sim/world/terrain_geometry.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace obskur::test::tiles {

using obskur::Engine;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::world::TerrainStyle;

inline glm::u8vec4 shaded(glm::u8vec4 c, int shade) {
    for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
    return c;
}

// A pattern that differs per tile, so a wrong tile, a shift or a wrong winner shows.
inline int pattern(int x, int y, int seed) {
    return ((x * 3 + y * 5 + seed * 7) % 11 == 0) ? 30 : (((x + y) / 4 + seed) % 2) * -12;
}

// A 32×16 diamond top tile (T = 16). A pixel is inside when the world point its centre shows,
// (u, v) from the cell's north corner, lies in [0, 16)²; pixel centres never fall on an edge, so
// neighbouring diamonds partition the plane exactly.
inline Image makeTop(glm::u8vec4 base, int seed) {
    Image image(32, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 32; ++x) {
            const float dx = float(x) + 0.5f - 16.0f, dy = float(y) + 0.5f;
            const float u = dy + dx / 2, v = dy - dx / 2;
            if (u < 0 || u >= 16 || v < 0 || v >= 16) continue;
            image.set(x, y, shaded(base, pattern(x, y, seed)));
        }
    }
    return image;
}

// A 16×24 cliff tile (T × (T/2 + L)): a parallelogram running down-right (south face) or
// down-left (east face). mark darkens the left (1), right (2) or both (3) ends on screen, the
// way cliff edge tiles differ.
inline Image makeCliff(glm::u8vec4 base, int seed, int mark, bool eastFace) {
    Image image(16, 24);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            // How far below the row's top edge the pixel centre is, in z.
            const float along = eastFace ? 16.0f - (float(x) + 0.5f) : float(x) + 0.5f;
            const float dz = float(y) + 0.5f - along / 2;
            if (dz < 0 || dz >= 16) continue;
            int shade = pattern(x, y, seed);
            if (((mark & 1) && x < 2) || ((mark & 2) && x > 13)) shade = -60;
            image.set(x, y, shaded(base, eastFace ? shade - 20 : shade));
        }
    }
    return image;
}

inline Image makeHero(glm::u8vec4 base) {
    Image image(16, 24);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool head = y < 8 && (x < 4 || x > 11);
            const bool gap = y > 19 && x > 6 && x < 9;
            const int shade = (x == 0 || x == 15 || y == 0 || y == 23) ? -50 : ((x + y) % 3) * 10;
            glm::u8vec4 c = base;
            for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
            image.set(x, y, head || gap ? glm::u8vec4(0, 0, 0, 0) : c);
        }
    }
    return image;
}

// Tile ids: 0, 1 grass variants; 2 dirt; 3 stone (the high block); 4–7 south cliff left,
// middle, right, single; 8 the plateau's moss; 9–12 east cliff left, middle, right, single.
struct Tiles {
    std::vector<Image> images{makeTop({70, 130, 60, 255}, 0),
                              makeTop({80, 140, 64, 255}, 1),
                              makeTop({140, 110, 80, 255}, 2),
                              makeTop({150, 150, 160, 255}, 3),
                              makeCliff({110, 85, 70, 255}, 4, 1, false),
                              makeCliff({110, 85, 70, 255}, 5, 0, false),
                              makeCliff({110, 85, 70, 255}, 6, 2, false),
                              makeCliff({110, 85, 70, 255}, 7, 3, false),
                              makeTop({120, 160, 90, 255}, 8),
                              makeCliff({110, 85, 70, 255}, 9, 1, true),
                              makeCliff({110, 85, 70, 255}, 10, 0, true),
                              makeCliff({110, 85, 70, 255}, 11, 2, true),
                              makeCliff({110, 85, 70, 255}, 12, 3, true)};
    std::vector<AtlasRegion> regions;

    explicit Tiles(Engine& engine) {
        for (const Image& image : images) {
            const auto r = engine.atlas().add(image);
            REQUIRE(r.has_value());
            regions.push_back(*r);
        }
    }

    static TerrainStyle style() {
        TerrainStyle s;
        s.tops = {{0, 1}, {2}, {3}, {8}};
        for (int i = 0; i < 4; ++i) {
            s.southCliff[i] = obskur::world::TileId(4 + i);
            s.eastCliff[i] = obskur::world::TileId(9 + i);
        }
        return s;
    }
};

} // namespace obskur::test::tiles
