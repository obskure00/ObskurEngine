#pragma once

// Collision walls from the height grid (ARCHITECTURE.md §8.1, §10.1, roadmap M3.5). The same
// height differences that draw cliff faces (terrain_geometry.hpp) become vertical wall segments
// with a z-span, so collision and visuals cannot disagree. Headless and Box2D-free: the physics
// layer turns the segments into static shapes.

#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>

#include <vector>

namespace obskur::world {

// The span of a wall that bounds the map: solid at every height.
inline constexpr float kUnboundedZ = 1.0e6f;

// A vertical wall over the segment a → b (world units, along a cell edge) that is solid for
// z ∈ [zBottom, zTop).
struct WallSegment {
    glm::vec2 a{0.0f, 0.0f};
    glm::vec2 b{0.0f, 0.0f};
    float zBottom = 0.0f;
    float zTop = 0.0f;

    friend bool operator==(const WallSegment&, const WallSegment&) = default;
};

// Wall pieces are measured every kWallStep world units along an edge, so ramp and stairs sides
// get walls that follow their slope in steps.
inline constexpr int kWallStep = 4;

// The walls of one chunk (floor 0): every cell edge the chunk owns where the surfaces on its two
// sides differ in height by half a unit or more. A chunk owns its cells' east and south edges,
// plus the map's west and north boundary where it touches them; the map's boundary is a wall of
// unbounded height. Holes and the outside of the map count as level 0, as in rendering (§10.2).
// Collinear pieces with the same span are merged into one segment (the height contour), so a
// straight cliff of any length is one segment. The order is deterministic.
std::vector<WallSegment> buildChunkWalls(const TileMap& map, glm::ivec2 chunk);

} // namespace obskur::world
