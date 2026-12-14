#pragma once

// The multi-level map that demo_m2 and demo_m3 share, built in code from the devart terrain
// sheet: plateaus with cliff faces, a raised block, pillars, ramps and stairs, a pond hole and a
// terraced hill.

#include "app/engine.hpp"
#include "core/log.hpp"
#include "render/atlas.hpp"
#include "sim/world/tile_map.hpp"
#include "tools/devart/devart.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace demo {

using obskur::render::AtlasRegion;
using obskur::world::CellShape;
using obskur::world::TileId;
using obskur::world::TileMap;
namespace devart = obskur::devart;

inline constexpr int T = devart::kTileSize;
inline constexpr glm::ivec2 kMapCells{48, 48};

// The terrain sheet's tiles, in TileId order.
inline constexpr const char* kTileNames[] = {
    "top_grass_0",
    "top_grass_1",
    "top_grass_2",
    "top_grass_3",
    "top_dirt_0",
    "top_dirt_1",
    "top_stone_0",
    "top_stone_1",
    "cliff_south_left",
    "cliff_south_middle",
    "cliff_south_right",
    "cliff_south_single",
    "cliff_east_left",
    "cliff_east_middle",
    "cliff_east_right",
    "cliff_east_single",
    "ramp_side_south_e",
    "ramp_side_south_w",
    "ramp_side_east_n",
    "ramp_side_east_s",
    "ramp_n",
    "ramp_w",
    "stairs_n",
};

enum Terrain : std::uint8_t { Grass = 0, Dirt = 1, Stone = 2 };

inline obskur::world::TerrainStyle style() {
    obskur::world::TerrainStyle s;
    s.tops = {{0, 1, 2, 3}, {4, 5}, {6, 7}};
    for (int i = 0; i < 4; ++i) {
        s.southCliff[i] = TileId(8 + i);
        s.eastCliff[i] = TileId(12 + i);
    }
    s.rampSouthSide[0] = 16;
    s.rampSouthSide[1] = 17;
    s.rampEastSide[0] = 18;
    s.rampEastSide[1] = 19;
    s.ramp[0] = 20; // rising north
    s.ramp[3] = 21; // rising west
    s.stairs[0] = 22;
    return s;
}

inline TileMap buildMap() {
    TileMap map({.size = kMapCells});
    // Dirt paths.
    map.fillTerrain({0, 22}, {kMapCells.x, 2}, Dirt);
    map.fillTerrain({12, 19}, {2, kMapCells.y - 19}, Dirt);
    // A plateau (level 1) with a ramp and stairs climbing north onto it from the path.
    map.fillLevel({8, 6}, {20, 12}, 1);
    map.setShape({12, 18}, CellShape::RampN);
    map.setShape({13, 18}, CellShape::RampN);
    map.setTerrain({12, 18}, Dirt);
    map.setTerrain({13, 18}, Dirt);
    map.setShape({20, 18}, CellShape::StairsN);
    // A stone block (level 2) on the plateau, with a ramp rising west onto it.
    map.fillLevel({14, 8}, {6, 4}, 2);
    map.fillTerrain({14, 8}, {6, 4}, Stone);
    map.setShape({20, 9}, CellShape::RampW);
    map.setLevel({20, 9}, 1);
    // Pillars.
    map.setLevel({32, 10}, 3);
    map.setTerrain({32, 10}, Stone);
    map.setLevel({36, 14}, 2);
    map.setTerrain({36, 14}, Stone);
    // A pond (a hole in the ground).
    map.fillLevel({28, 28}, {4, 3}, obskur::world::kHole);
    // A terraced hill to the south-east: level 1 with a level-2 top, stairs up from the north
    // path... and a ramp from the south.
    map.fillLevel({34, 30}, {11, 11}, 1);
    map.fillLevel({38, 33}, {5, 5}, 2);
    map.fillTerrain({38, 33}, {5, 5}, Stone);
    map.setShape({36, 41}, CellShape::RampN);
    map.setTerrain({36, 41}, Dirt);
    map.setShape({40, 38}, CellShape::StairsN);
    map.setLevel({40, 38}, 1);
    return map;
}

// The devart sheets in the atlas: the terrain tiles in TileId order and the character sheet.
struct Art {
    std::vector<AtlasRegion> tiles;
    AtlasRegion character{};
};

inline std::optional<Art> loadArt(obskur::Engine& engine) {
    const devart::Output art = devart::generate(devart::kDefaultSeed);
    const std::vector<obskur::assets::Image> sheets{art.terrain, art.character};
    const auto regions = engine.atlas().add(sheets);
    if (!regions[0] || !regions[1]) {
        obskur::log::error("demo: could not add the devart sheets to the atlas");
        return std::nullopt;
    }
    Art out;
    for (const char* name : kTileNames) {
        const devart::TerrainTile* t = devart::findTerrainTile(art, name);
        AtlasRegion r = *regions[0];
        if (t != nullptr) {
            r.pos += t->pos;
            r.size = r.capacity = t->size;
        } else {
            obskur::log::error("demo: devart has no terrain tile '{}'", name);
            r.size = r.capacity = {0, 0};
        }
        out.tiles.push_back(r);
    }
    out.character = *regions[1];
    return out;
}

// One frame of the character sheet: row dir (south, west, east, north), column frame.
inline AtlasRegion characterFrame(const AtlasRegion& sheet, int dir, int frame) {
    AtlasRegion r = sheet;
    r.pos += glm::ivec2(frame * devart::kCharacterFrame.x, dir * devart::kCharacterFrame.y);
    r.size = r.capacity = devart::kCharacterFrame;
    return r;
}

} // namespace demo
