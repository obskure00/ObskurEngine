#include "sim/world/terrain_geometry.hpp"

#include <glm/common.hpp>

#include <algorithm>

namespace obskur::world {
namespace {

// The level a cliff face falls to: the south neighbour's, with holes and the map edge at 0.
int levelBelow(const TileMap& map, glm::ivec2 south, int floor) {
    const std::uint8_t l = map.level(south, floor);
    return l == kHole ? 0 : int(l);
}

void include(ChunkGeometry& g, const TerrainQuad& q, bool& first) {
    if (first) {
        g.boundsMin = q.pos;
        g.boundsMax = q.pos + q.size;
        first = false;
        return;
    }
    g.boundsMin = glm::min(g.boundsMin, q.pos);
    g.boundsMax = glm::max(g.boundsMax, q.pos + q.size);
}

} // namespace

std::uint32_t cellHash(glm::ivec2 cell, int floor) {
    // A small integer mix (the same on every platform).
    std::uint32_t h = std::uint32_t(cell.x) * 0x9E3779B1u ^ std::uint32_t(cell.y) * 0x85EBCA77u ^
                      std::uint32_t(floor) * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

bool hasFaceRow(const TileMap& map, glm::ivec2 cell, int level, int floor) {
    const std::uint8_t h = map.level(cell, floor);
    if (h == kHole || level >= int(h) || level < 0) return false;
    return levelBelow(map, cell + glm::ivec2(0, 1), floor) <= level;
}

ChunkGeometry buildChunkGeometry(const TileMap& map, glm::ivec2 chunk, const TerrainStyle& style) {
    ChunkGeometry g;
    g.chunk = chunk;
    const int T = map.tileSize();
    const int L = map.levelHeight();
    const glm::ivec2 first = map.chunkFirstCell(chunk);
    const glm::ivec2 count = map.chunkCellCount(chunk);
    bool empty = true;

    for (int floor = 0; floor < map.floorCount(); ++floor) {
        // 1. Tops.
        for (int cy = first.y; cy < first.y + count.y; ++cy) {
            for (int cx = first.x; cx < first.x + count.x; ++cx) {
                const glm::ivec2 cell{cx, cy};
                const std::uint8_t h = map.level(cell, floor);
                if (h == kHole) continue;
                const std::uint8_t terrain = map.terrain(cell, floor);
                if (terrain >= style.tops.size() || style.tops[terrain].empty()) continue;
                const auto& variants = style.tops[terrain];
                const TileId tile = variants[cellHash(cell, floor) % variants.size()];
                if (tile == kNoTile) continue;
                const int z = int(h) * L;
                TerrainQuad q{.pos = {cx * T, cy * T - z},
                              .size = {T, T},
                              .tile = tile,
                              .surface = TerrainSurface::Top,
                              .plane = flatPlane(float(z)),
                              .cell = cell,
                              .floor = floor,
                              .level = int(h)};
                include(g, q, empty);
                g.quads.push_back(q);
            }
        }
        // 2. Cliff faces, one row per level, at the cell's southern edge.
        for (int cy = first.y; cy < first.y + count.y; ++cy) {
            for (int cx = first.x; cx < first.x + count.x; ++cx) {
                const glm::ivec2 cell{cx, cy};
                const std::uint8_t h = map.level(cell, floor);
                if (h == kHole) continue;
                const int below = levelBelow(map, cell + glm::ivec2(0, 1), floor);
                const int y0 = (cy + 1) * T;
                for (int level = int(h) - 1; level >= below; --level) {
                    const bool west = hasFaceRow(map, cell - glm::ivec2(1, 0), level, floor);
                    const bool east = hasFaceRow(map, cell + glm::ivec2(1, 0), level, floor);
                    const CliffEdge edge = west && east ? CliffEdge::Middle
                                           : east       ? CliffEdge::Left
                                           : west       ? CliffEdge::Right
                                                        : CliffEdge::Single;
                    const TileId tile = style.cliff[static_cast<int>(edge)];
                    if (tile == kNoTile) continue;
                    TerrainQuad q{.pos = {cx * T, y0 - (level + 1) * L},
                                  .size = {T, L},
                                  .tile = tile,
                                  .surface = TerrainSurface::Face,
                                  .plane = uprightPlane(float(y0)),
                                  .cell = cell,
                                  .floor = floor,
                                  .level = level,
                                  .edge = edge};
                    include(g, q, empty);
                    g.quads.push_back(q);
                }
            }
        }
    }
    return g;
}

} // namespace obskur::world
