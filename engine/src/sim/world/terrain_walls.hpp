#pragma once

// Collision walls from the height grid (ARCHITECTURE.md §8.1, §10.1, roadmap M3.5). The same
// height differences that draw cliff faces (terrain_geometry.hpp) become vertical wall segments
// with a z-span, so collision and visuals cannot disagree. Headless and Box2D-free: the physics
// layer turns the segments into static shapes.

#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <optional>
#include <vector>

namespace obskur::world {

// The span of a wall that bounds the map: solid at every height.
inline constexpr float kUnboundedZ = 1.0e6f;

// A vertical wall over the segment a → b (world units, along a cell edge) that is solid for
// z ∈ [zBottom, zTop).
// ledge: the top of the wall is a floor edge a body can walk off (§8.2 ledge policies). It is
// false for the map boundary and where the lower side carries another floor at the top's height
// (a bridge leaving a plateau), so walkers are not held there.
struct WallSegment {
    glm::vec2 a{0.0f, 0.0f};
    glm::vec2 b{0.0f, 0.0f};
    float zBottom = 0.0f;
    float zTop = 0.0f;
    bool ledge = true;

    friend bool operator==(const WallSegment&, const WallSegment&) = default;
};

// Wall pieces are measured every kWallStep world units along an edge, so ramp and stairs sides
// get walls that follow their slope in steps.
inline constexpr int kWallStep = 4;

// The walls of one chunk: every cell edge the chunk owns where the surfaces on its two sides
// differ in height by half a unit or more. A chunk owns its cells' east and south edges, plus the
// map's west and north boundary where it touches them; the map's boundary is a wall of unbounded
// height. On floor 0, holes and the outside of the map count as level 0, as in rendering (§10.2).
// Upper floors (bridges, balconies, §10.6) are decks kDeckThickness(map) thick: their edges
// toward a hole of the same floor are ledge walls under the deck's top, unless another floor
// continues at that height (the deck's end on a plateau).
// Collinear pieces with the same span are merged into one segment (the height contour), so a
// straight cliff of any length is one segment. The order is deterministic.
std::vector<WallSegment> buildChunkWalls(const TileMap& map, glm::ivec2 chunk);

// How thick an upper-floor deck is: half a level.
inline float deckThickness(const TileMap& map) {
    return 0.5f * static_cast<float>(map.levelHeight());
}

// Floor supporting a foot point, or -1 over a hole. Ties favour the lower floor index.
int supportFloor(const TileMap& map, glm::vec3 foot);
// Underside of the nearest higher deck above the feet, if present.
std::optional<float> ceilingZ(const TileMap& map, glm::vec3 foot, float stepUp);

// The ground under a point (§8.3, §10.6): the highest floor surface at xy that is at or below
// maxZ (body.z + stepUp), interpolated across ramps and stairs; nothing over a hole on every
// floor (or outside the map).
std::optional<float> groundZ(const TileMap& map, glm::vec2 xy, float maxZ);

} // namespace obskur::world
