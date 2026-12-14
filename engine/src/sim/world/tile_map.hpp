#pragma once

// The runtime map model (ARCHITECTURE.md §10.1, roadmap M2.3). The height grid is the single
// source of truth for rendering, physics and the shadow heightfield: cliff faces (and, from M3,
// collision walls) are generated from its height differences, so they cannot disagree.
//
// Headless (sim): no GL. sim/world/terrain_geometry.hpp turns it into quads.

#include <glm/vec2.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::world {

// Elevation level of a cell that has no floor (a pit, or the gap under a bridge on an upper
// floor, §10.6).
inline constexpr std::uint8_t kHole = 255;

// The shape of a cell's surface. Ramps rise toward the named direction; stairs climb north or
// south; a half step is raised by half a level. Ramps and stairs get their geometry in M2.4;
// until then every shape is drawn as a full flat top.
enum class CellShape : std::uint8_t {
    Full = 0,
    RampN,
    RampE,
    RampS,
    RampW,
    StairsN,
    StairsS,
    HalfStep,
};

struct TileMapDesc {
    int tileSize = 16;    // T: cell edge in world pixels (§4.1)
    int levelHeight = 16; // L: height of one elevation level in world pixels (§4.1)
    glm::ivec2 size{0, 0}; // width and height in cells
    int chunkSize = 32;   // cells per chunk edge (§10.4)
    int floors = 1;       // stacked floors (§10.6); usually one
};

// One floor: per-cell elevation level, shape and terrain type, row-major (index cy·width + cx).
struct Floor {
    std::vector<std::uint8_t> height;  // level per cell; kHole = no floor
    std::vector<std::uint8_t> shape;   // CellShape
    std::vector<std::uint8_t> terrain; // terrain type (grass, dirt, stone, water...), game-defined
};

class TileMap {
public:
    TileMap() = default;
    // Every cell of every floor starts at level 0, full, terrain 0. Sizes below 1 become 1.
    explicit TileMap(const TileMapDesc& desc);

    int tileSize() const { return desc_.tileSize; }
    int levelHeight() const { return desc_.levelHeight; }
    glm::ivec2 size() const { return desc_.size; }
    int width() const { return desc_.size.x; }
    int height() const { return desc_.size.y; }
    int chunkSize() const { return desc_.chunkSize; }
    int floorCount() const { return static_cast<int>(floors_.size()); }

    bool contains(glm::ivec2 cell) const {
        return cell.x >= 0 && cell.y >= 0 && cell.x < desc_.size.x && cell.y < desc_.size.y;
    }
    std::size_t index(glm::ivec2 cell) const {
        return static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(desc_.size.x) +
               static_cast<std::size_t>(cell.x);
    }

    // Cells outside the map read as holes, full, terrain 0; writes outside it are ignored.
    std::uint8_t level(glm::ivec2 cell, int floor = 0) const;
    CellShape shape(glm::ivec2 cell, int floor = 0) const;
    std::uint8_t terrain(glm::ivec2 cell, int floor = 0) const;
    void setLevel(glm::ivec2 cell, std::uint8_t level, int floor = 0);
    void setShape(glm::ivec2 cell, CellShape shape, int floor = 0);
    void setTerrain(glm::ivec2 cell, std::uint8_t terrain, int floor = 0);
    // Fills the rectangle [min, min + size) of cells, clipped to the map.
    void fillLevel(glm::ivec2 min, glm::ivec2 size, std::uint8_t level, int floor = 0);
    void fillTerrain(glm::ivec2 min, glm::ivec2 size, std::uint8_t terrain, int floor = 0);

    // The world height z of a cell's top (level · L), for a cell that is not a hole.
    int topZ(glm::ivec2 cell, int floor = 0) const { return level(cell, floor) * levelHeight(); }

    // Chunks (§10.4): the map is split into chunkSize × chunkSize cells; the last row and column
    // of chunks may be smaller.
    glm::ivec2 chunkCount() const;
    glm::ivec2 chunkOf(glm::ivec2 cell) const;
    // The cells of a chunk: [first, first + size).
    glm::ivec2 chunkFirstCell(glm::ivec2 chunk) const;
    glm::ivec2 chunkCellCount(glm::ivec2 chunk) const;

    const Floor& floor(int f) const { return floors_[static_cast<std::size_t>(f)]; }

private:
    bool valid(glm::ivec2 cell, int floor) const {
        return contains(cell) && floor >= 0 && floor < floorCount();
    }

    TileMapDesc desc_{};
    std::vector<Floor> floors_;
};

} // namespace obskur::world
