#include "sim/world/terrain_geometry.hpp"

#include <glm/common.hpp>

#include <algorithm>

namespace obskur::world {
namespace {

// The neighbour a face looks at.
glm::ivec2 step(Facing facing) {
    return facing == Facing::South ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
}

// The level a cliff face falls to: the neighbour's, with holes and the map edge at 0.
int levelBelow(const TileMap& map, glm::ivec2 neighbour, int floor) {
    const std::uint8_t l = map.level(neighbour, floor);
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

bool hasFaceRow(const TileMap& map, glm::ivec2 cell, int level, Facing facing, int floor) {
    const std::uint8_t h = map.level(cell, floor);
    if (h == kHole || level >= int(h) || level < 0) return false;
    return levelBelow(map, cell + step(facing), floor) <= level;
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
                TerrainQuad q{.pos = {(cx - cy - 1) * T, (cx + cy) * T / 2 - z},
                              .size = {2 * T, T},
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
        // 2. Cliff faces, one row per level: south faces, then east faces.
        for (const Facing facing : {Facing::South, Facing::East}) {
            const bool south = facing == Facing::South;
            // The neighbours along the face, as seen on screen: a south face runs along x
            // (west is left), an east face along y (south is left).
            const glm::ivec2 left = south ? glm::ivec2(-1, 0) : glm::ivec2(0, 1);
            const TileId* tiles = south ? style.southCliff : style.eastCliff;
            for (int cy = first.y; cy < first.y + count.y; ++cy) {
                for (int cx = first.x; cx < first.x + count.x; ++cx) {
                    const glm::ivec2 cell{cx, cy};
                    const std::uint8_t h = map.level(cell, floor);
                    if (h == kHole) continue;
                    const int below = levelBelow(map, cell + step(facing), floor);
                    const int x = south ? (cx - cy - 1) * T : (cx - cy) * T;
                    for (int level = int(h) - 1; level >= below; --level) {
                        const bool l = hasFaceRow(map, cell + left, level, facing, floor);
                        const bool r = hasFaceRow(map, cell - left, level, facing, floor);
                        const CliffEdge edge = l && r ? CliffEdge::Middle
                                               : r    ? CliffEdge::Left
                                               : l    ? CliffEdge::Right
                                                      : CliffEdge::Single;
                        const TileId tile = tiles[static_cast<int>(edge)];
                        if (tile == kNoTile) continue;
                        TerrainQuad q{.pos = {x, (cx + cy + 1) * T / 2 - (level + 1) * L},
                                      .size = {T, T / 2 + L},
                                      .tile = tile,
                                      .surface = south ? TerrainSurface::SouthFace
                                                       : TerrainSurface::EastFace,
                                      .plane = south ? southFacePlane(float((cy + 1) * T))
                                                     : eastFacePlane(float((cx + 1) * T)),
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
    }
    return g;
}

} // namespace obskur::world
