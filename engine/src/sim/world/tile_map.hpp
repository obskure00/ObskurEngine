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

// A tile of the game's tilesets; render/terrain.hpp maps them to atlas regions.
using TileId = std::uint16_t;
inline constexpr TileId kNoTile = 0xFFFF;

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
// The tile overrides come from a Tiled map (§13.1): a Ground tile replaces the terrain's top, a
// CliffFace tile every generated row of that face; kNoTile keeps the generated tile.
struct Floor {
    std::vector<std::uint8_t> height;  // level per cell; kHole = no floor
    std::vector<std::uint8_t> shape;   // CellShape
    std::vector<std::uint8_t> terrain; // terrain type (grass, dirt, stone, water...), game-defined
    std::vector<TileId> top; // Ground layer tile
    std::vector<TileId> southFace; // CliffFace layers
    std::vector<TileId> eastFace;
};

// How a decor tile stands on its cell (§13.1 `surface`).
enum class DecorSurface : std::uint8_t { Flat, South, East, Billboard };

// An extra tile drawn on a cell (a Tiled Decor layer): its image's bottom-left corner sits on the
// bottom-left corner of the cell's diamond at the cell's surface height plus zOffset, as Tiled
// draws it, shifted by the tileset's drawing offset.
struct DecorTile {
    glm::ivec2 cell{0, 0};
    int floor = 0;
    TileId tile = kNoTile;
    DecorSurface surface = DecorSurface::Flat;
    float zOffset = 0.0f;
    bool flipX = false;
    friend bool operator==(const DecorTile&, const DecorTile&) = default;
};

// A ground-cover cell (§11, §13.1 `GroundCover`, roadmap M8.3): the cell scatters `density`
// items on average (the fraction is a chance of one more) from the style's cover set `set`.
struct CoverCell {
    glm::ivec2 cell{0, 0};
    int floor = 0;
    std::uint16_t set = 0;
    float density = 3.0f;
    friend bool operator==(const CoverCell&, const CoverCell&) = default;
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

    // Tile overrides (kNoTile: the generated tile). Outside the map they read kNoTile.
    TileId topTile(glm::ivec2 cell, int floor = 0) const;
    void setTopTile(glm::ivec2 cell, TileId tile, int floor = 0);
    TileId faceTile(glm::ivec2 cell, bool south, int floor = 0) const;
    void setFaceTile(glm::ivec2 cell, bool south, TileId tile, int floor = 0);

    // Decor tiles, in drawing order.
    const std::vector<DecorTile>& decor() const { return decor_; }
    void addDecor(const DecorTile& d) { decor_.push_back(d); }
    void clearDecor() { decor_.clear(); }

    // Ground-cover cells (M8.3), in painting order.
    const std::vector<CoverCell>& cover() const { return cover_; }
    void addCover(const CoverCell& c) { cover_.push_back(c); }
    void clearCover() { cover_.clear(); }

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
    std::vector<DecorTile> decor_;
    std::vector<CoverCell> cover_;
};

} // namespace obskur::world
