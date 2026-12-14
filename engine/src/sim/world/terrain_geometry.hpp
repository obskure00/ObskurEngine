#pragma once

// Terrain to geometry (ARCHITECTURE.md §10.2, roadmap M2.3): the quads of one chunk of a TileMap,
// built from its height grid alone.
//
// For each cell at level h (z = h·L):
// 1. Top surface: a flat T×T quad at height z, with a tile chosen from the cell's terrain.
// 2. Cliff face: if the south neighbour is lower (level h' < h; a hole or the map's southern
//    edge counts as level 0), one upright T×L quad per level between h' and h, standing at
//    y = (cy + 1)·T. Each row picks the left, middle, right or single cliff tile from whether the
//    west and east neighbours continue the face on that row (§10.2, §10.3).
// 3. North, east and west edges produce no geometry; the artist draws them into the top tiles.
//
// Headless: tiles are ids into the game's tileset; render/terrain.hpp maps them to atlas regions
// and keeps each chunk's quads in a static instance buffer (§10.4).

#include "core/projection.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <vector>

namespace obskur::world {

using TileId = std::uint16_t;
inline constexpr TileId kNoTile = 0xFFFF;

// Where a cliff tile sits along a run of face: at its west end, inside it, at its east end, or
// alone (both ends).
enum class CliffEdge : std::uint8_t { Left = 0, Middle = 1, Right = 2, Single = 3 };

// Which tiles the generated geometry uses: data, not code (§10.3).
struct TerrainStyle {
    // Top tiles per terrain type. A terrain with several variants picks one per cell from a hash
    // of the cell, so the choice is stable. Terrain types without tiles draw no top.
    std::vector<std::vector<TileId>> tops;
    // Cliff face tiles by CliffEdge (T×L each).
    TileId cliff[4] = {kNoTile, kNoTile, kNoTile, kNoTile};
};

enum class TerrainSurface : std::uint8_t {
    Top, // flat (render::SurfaceKind::Flat)
    Face, // upright (render::SurfaceKind::Upright)
};

// One generated quad. pos is its top-left corner in projected world pixels (x, y − z), size its
// extent in pixels; it shows `tile` one texel per pixel.
struct TerrainQuad {
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};
    TileId tile = kNoTile;
    TerrainSurface surface = TerrainSurface::Top;
    NearnessPlane plane{};
    glm::ivec2 cell{0, 0}; // the cell that produced it
    int floor = 0;
    // Faces: the level of this row (its z span is [level·L, (level + 1)·L)) and its edge.
    int level = 0;
    CliffEdge edge = CliffEdge::Middle;

    bool operator==(const TerrainQuad&) const = default;
};

struct ChunkGeometry {
    glm::ivec2 chunk{0, 0};
    std::vector<TerrainQuad> quads; // tops first, then faces, each in cell order
    // The projected rectangle covering every quad: [boundsMin, boundsMax). Empty when there are
    // no quads (boundsMin == boundsMax).
    glm::ivec2 boundsMin{0, 0};
    glm::ivec2 boundsMax{0, 0};
};

// The stable variant choice for a cell: a hash of its coordinates and floor.
std::uint32_t cellHash(glm::ivec2 cell, int floor);

// Whether the cell at `cell` has a cliff face on the given level: it is higher than level and
// its south neighbour (a hole or past the map edge: level 0) is at or below it.
bool hasFaceRow(const TileMap& map, glm::ivec2 cell, int level, int floor = 0);

// Builds a chunk's geometry. Neighbours across chunk edges are read from the map, so adjacent
// chunks join without seams.
ChunkGeometry buildChunkGeometry(const TileMap& map, glm::ivec2 chunk, const TerrainStyle& style);

} // namespace obskur::world
