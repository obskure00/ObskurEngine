#pragma once

// Terrain to geometry (ARCHITECTURE.md §10.2, roadmap M2.3): the quads of one chunk of a TileMap,
// built from its height grid alone.
//
// 2:1 isometric (§4.1): a T×T cell is a 2T×T diamond on screen and a level is L pixels high.
// For each cell (cx, cy) at level h (z = h·L):
// 1. Top surface: a flat diamond quad at height z, 2T×T at ((cx − cy − 1)·T, (cx + cy)·T/2 − z),
//    with a tile chosen from the cell's terrain.
// 2. South face: if the south neighbour (cx, cy + 1) is lower (level h' < h; a hole or the map's
//    edge counts as level 0), one south-facing upright per level between h' and h, standing at
//    y = (cy + 1)·T. On screen each row is a parallelogram running down-right in a T×(T/2 + L)
//    box at x (cx − cy − 1)·T.
// 3. East face: the same for the east neighbour (cx + 1, cy), an east-facing upright at
//    x = (cx + 1)·T, running down-left in a T×(T/2 + L) box at x (cx − cy)·T.
// 4. Each face row picks the left, middle, right or single cliff tile from whether the
//    neighbours along the face continue it on that row: west and east for a south face, south
//    (screen left) and north (screen right) for an east face (§10.2, §10.3).
// 5. Ramps and stairs (roadmap M2.4): instead of a flat top, a quad with a general nearness
//    plane (§4.3) through the cell's sloped surface, which rises one level toward the shape's
//    direction. A side whose ends differ (the east side of a ramp rising north or south, the
//    south side of one rising east or west) stands on a triangular face row with its own tile;
//    full rows below it and on a raised side come from the cliff tiles. With L = T, a slope
//    rising south or east contains the view direction (1, 1, 1) and is seen edge-on: it has no
//    top quad, and its raised side shows as cliff rows.
// 6. North and west edges produce no geometry; the artist draws them into the top tiles.
//
// Headless: tiles are ids into the game's tileset; render/terrain.hpp maps them to atlas regions
// and keeps each chunk's quads in a static instance buffer (§10.4).

#include "core/projection.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace obskur::world {

// Where a cliff tile sits along a run of face, as seen on screen: at its left end, inside it, at
// its right end, or alone (both ends).
enum class CliffEdge : std::uint8_t { Left = 0, Middle = 1, Right = 2, Single = 3 };

// Where a face row sits in its column of rows (one per level): the top row under the cell's
// surface, the bottom row on the lower neighbour, both (a one-level cliff) or neither.
enum class CliffRow : std::uint8_t { Any, Top, Middle, Bottom, Single };

// A cliff-face tile rule (§10.3, roadmap M4.5): rows of `facing` faces matching every condition
// use one of `tiles` (a stable choice per cell and level). Unset conditions match anything:
// edge (−1 = any, else a CliffEdge), row, and terrain (−1 = any, else the terrain type of the
// cell that owns the face). Rules are tried in order and the first match wins; the plain
// southCliff / eastCliff tiles are the fallback.
struct CliffRule {
    bool south = true;
    int edge = -1;
    CliffRow row = CliffRow::Any;
    int terrain = -1;
    std::vector<TileId> tiles;

    // Whether a row with this edge, position and terrain matches.
    bool matches(bool southFace, CliffEdge e, bool top, bool bottom, int cellTerrain) const;
};

// Which tiles the generated geometry uses: data, not code (§10.3).
struct TerrainStyle {
    struct Transition {
        int from = 0;
        int to = 0;
        unsigned edges = 0; // N E S W
        unsigned corners = 0; // NE SE SW NW
        std::vector<TileId> tiles;
    };
    // Top tiles per terrain type. A terrain with several variants picks one per cell from a hash
    // of the cell, so the choice is stable. Terrain types without tiles draw no top.
    std::vector<std::vector<TileId>> tops;
    // Cliff face tiles by CliffEdge, T×(T/2 + L) each: south faces (running down-right) and
    // east faces (running down-left), drawn in projection with transparent corners.
    TileId southCliff[4] = {kNoTile, kNoTile, kNoTile, kNoTile};
    TileId eastCliff[4] = {kNoTile, kNoTile, kNoTile, kNoTile};
    // Ramp surface tiles rising north, east, south and west: 2T wide and as tall as the rows
    // the ramp's corners span (T + L rising north or west). Texels outside the sloped diamond are
    // transparent.
    TileId ramp[4] = {kNoTile, kNoTile, kNoTile, kNoTile};
    // Stairs climbing north and south, sized like ramp[0] and ramp[2].
    TileId stairs[2] = {kNoTile, kNoTile};
    // The triangular T×(T/2 + L) face rows under a sloped side: south sides of ramps rising east
    // and west; east sides of ramps and stairs rising north and south.
    TileId rampSouthSide[2] = {kNoTile, kNoTile};
    TileId rampEastSide[2] = {kNoTile, kNoTile};
    // Cliff-face rules, tried before southCliff / eastCliff (roadmap M4.5). Ordered; maps from
    // Tiled sort them most specific first (scene/map_loader.hpp).
    std::vector<CliffRule> cliffRules;
    std::vector<Transition> transitions;
    std::uint32_t terrainSeed = 0;

    // Per tile, by TileId (optional; tiles past the end use the defaults): the image size and
    // drawing offset decor tiles are placed with, and tile animation (§10.4): frames side by side
    // in the atlas, each frameMs long. Maps from Tiled fill it (scene/map_loader.hpp).
    struct TileDraw {
        glm::ivec2 size{0, 0};
        glm::ivec2 offset{0, 0};
        std::uint16_t frames = 1;
        std::uint16_t frameMs = 0;
        // Water (§11, roadmap M8.5): its texels are the water material, which reflects.
        bool water = false;
        // Palette cycling (M8.6): the scene's cycle table its texels use (1-based; 0: none).
        std::uint8_t cycle = 0;
        // Occlusion reveal (M8.7): roofs and canopies that dither out around the focus.
        bool reveal = false;
        std::uint16_t topWeight = 1;
    };
    std::vector<TileDraw> tiles;
    const TileDraw* draw(TileId id) const { return id < tiles.size() ? &tiles[id] : nullptr; }

    // Ground cover (§11, roadmap M8.3): weighted sets of tufts, flowers and pebbles that
    // CoverCells scatter. Each item stands as a billboard on its foot (the bottom-centre texel
    // of its tile, TileDraw::size), sways with the wind by `sway` pixels per unit of
    // fx::swayAt and bends up to `bend` pixels away from actors standing next to it.
    struct CoverItem {
        TileId tile = kNoTile;
        float weight = 1.0f;
        float sway = 0.5f;
        float bend = 3.0f;
    };
    struct CoverSet {
        std::vector<CoverItem> items;
    };
    std::vector<CoverSet> coverSets;
    // Mixed into every cell's scatter seed: the same map and seed give the same meadow.
    std::uint32_t coverSeed = 0;
};

enum class TerrainSurface : std::uint8_t {
    Top, // flat (render::SurfaceKind::Flat)
    SouthFace, // south-facing upright (render::SurfaceKind::Upright)
    EastFace, // east-facing upright (render::SurfaceKind::Upright)
    Slope, // a ramp or stairs: a general plane (render::SurfaceKind::Plane)
    Billboard, // a decor tile standing up facing the camera (render::SurfaceKind::Upright)
};

// One generated quad. pos is its top-left corner in projected world pixels
// (x − y, (x + y)/2 − z), size its extent in pixels; it shows `tile` one texel per pixel.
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
    // Tile animation (TerrainStyle::TileDraw) and a horizontal flip (decor tiles).
    std::uint16_t animFrames = 1;
    std::uint16_t animMs = 0;
    bool flipX = false;
    // Ground cover (M8.3): wind sway per unit of fx::swayAt and the bend away from actors, in
    // pixels at the top row; 0 for everything else.
    float sway = 0.0f;
    float bend = 0.0f;
    // Its tile is water (TerrainStyle::TileDraw::water, M8.5).
    bool water = false;
    std::uint8_t cycle = 0; // TileDraw::cycle (M8.6)
    bool reveal = false; // TileDraw::reveal (M8.7)

    bool operator==(const TerrainQuad&) const = default;
};

struct ChunkGeometry {
    glm::ivec2 chunk{0, 0};
    std::vector<TerrainQuad> quads; // tops, then faces, each in cell order, then decor, then cover
    // The projected rectangle covering every quad: [boundsMin, boundsMax). Empty when there are
    // no quads (boundsMin == boundsMax).
    glm::ivec2 boundsMin{0, 0};
    glm::ivec2 boundsMax{0, 0};
};

// The stable variant choice for a cell: a hash of its coordinates and floor.
std::uint32_t cellHash(glm::ivec2 cell, int floor);

enum class Facing : std::uint8_t { South, East };

// The tile of a cliff-face row: the first matching rule's (a variant picked by cell, floor and
// level), else the style's plain tile for the edge. top / bottom: the row is the top or bottom
// one of the cell's face (both for a one-level cliff).
TileId cliffTile(const TerrainStyle& style, bool south, CliffEdge edge, bool top, bool bottom,
                 int terrain, glm::ivec2 cell, int floor, int level);

// Whether the cell at `cell` has a full cliff face row of the given facing on the given level:
// its south (or east) side is higher than level along its whole length, and the neighbour on
// that side (a hole or past the map edge: level 0) is at or below it.
bool hasFaceRow(const TileMap& map, glm::ivec2 cell, int level, Facing facing, int floor = 0);

// The height of the terrain surface at world point xy inside `cell` (§8: ground query), in world
// pixels: the cell's level, interpolated across a ramp or stairs; nothing for a hole.
std::optional<float> surfaceZ(const TileMap& map, glm::ivec2 cell, glm::vec2 xy, int floor = 0);

// Builds a chunk's geometry. Neighbours across chunk edges are read from the map, so adjacent
// chunks join without seams.
ChunkGeometry buildChunkGeometry(const TileMap& map, glm::ivec2 chunk, const TerrainStyle& style);

} // namespace obskur::world
