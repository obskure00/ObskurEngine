#include "sim/world/terrain_geometry.hpp"

#include "core/rng.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace obskur::world {
namespace {

bool sloped(CellShape s) {
    return s == CellShape::RampN || s == CellShape::RampE || s == CellShape::RampS ||
           s == CellShape::RampW || s == CellShape::StairsN || s == CellShape::StairsS;
}

// The levels of a cell's corners, NW, NE, SW, SE: its level, plus one on the raised side of a
// ramp or stairs.
std::array<int, 4> cornerLevels(CellShape shape, int h) {
    switch (shape) {
    case CellShape::RampN:
    case CellShape::StairsN:
        return {h + 1, h + 1, h, h};
    case CellShape::RampS:
    case CellShape::StairsS:
        return {h, h, h + 1, h + 1};
    case CellShape::RampE:
        return {h, h + 1, h, h + 1};
    case CellShape::RampW:
        return {h + 1, h, h + 1, h};
    default:
        return {h, h, h, h};
    }
}

enum Corner { kNW = 0, kNE = 1, kSW = 2, kSE = 3 };

// The levels at the two ends of one side of a cell, or kHole twice for a hole.
struct SideLevels {
    int a = kHole;
    int b = kHole;
    bool hole() const { return a == kHole; }
    int low() const { return std::min(a, b); }
    bool slopedSide() const { return a != b; }
};

SideLevels side(const TileMap& map, glm::ivec2 cell, int floor, Corner c0, Corner c1) {
    const std::uint8_t h = map.level(cell, floor);
    if (h == kHole) return {};
    const std::array<int, 4> c = cornerLevels(map.shape(cell, floor), int(h));
    return {c[c0], c[c1]};
}

// A cell's south or east side, where its faces of that facing stand.
SideLevels faceSide(const TileMap& map, glm::ivec2 cell, Facing facing, int floor) {
    return facing == Facing::South ? side(map, cell, floor, kSW, kSE)
                                   : side(map, cell, floor, kNE, kSE);
}

// The level a cliff face falls to: the lower end of the neighbour's facing side (north for a
// south face, west for an east face), with holes and the map edge at 0.
int levelBelow(const TileMap& map, glm::ivec2 cell, Facing facing, int floor) {
    const SideLevels s = facing == Facing::South
                             ? side(map, cell + glm::ivec2(0, 1), floor, kNW, kNE)
                             : side(map, cell + glm::ivec2(1, 0), floor, kNW, kSW);
    return s.hole() ? 0 : s.low();
}

// The top of a side's full face rows: its level, or the lower end of a sloped side (whose
// level row is a triangle).
int flatTop(const SideLevels& s) {
    return s.low();
}

// The surface tile of a sloped shape.
TileId slopeTile(const TerrainStyle& style, CellShape shape) {
    switch (shape) {
    case CellShape::RampN:
        return style.ramp[0];
    case CellShape::RampE:
        return style.ramp[1];
    case CellShape::RampS:
        return style.ramp[2];
    case CellShape::RampW:
        return style.ramp[3];
    case CellShape::StairsN:
        return style.stairs[0];
    case CellShape::StairsS:
        return style.stairs[1];
    default:
        return kNoTile;
    }
}

// The triangular side tile under a sloped side: south sides of ramps rising east or west, east
// sides of ramps and stairs rising north or south.
TileId rampSideTile(const TerrainStyle& style, CellShape shape, Facing facing) {
    if (facing == Facing::South) {
        if (shape == CellShape::RampE) return style.rampSouthSide[0];
        if (shape == CellShape::RampW) return style.rampSouthSide[1];
        return kNoTile;
    }
    if (shape == CellShape::RampN || shape == CellShape::StairsN) return style.rampEastSide[0];
    if (shape == CellShape::RampS || shape == CellShape::StairsS) return style.rampEastSide[1];
    return kNoTile;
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

bool CliffRule::matches(bool southFace, CliffEdge e, bool top, bool bottom, int cellTerrain) const {
    if (southFace != south) return false;
    if (edge >= 0 && edge != static_cast<int>(e)) return false;
    if (terrain >= 0 && terrain != cellTerrain) return false;
    switch (row) {
    case CliffRow::Any:
        return true;
    case CliffRow::Top:
        return top;
    case CliffRow::Bottom:
        return bottom;
    case CliffRow::Middle:
        return !top && !bottom;
    case CliffRow::Single:
        return top && bottom;
    }
    return false;
}

TileId cliffTile(const TerrainStyle& style, bool south, CliffEdge edge, bool top, bool bottom,
                 int terrain, glm::ivec2 cell, int floor, int level) {
    for (const CliffRule& rule : style.cliffRules) {
        if (rule.tiles.empty() || !rule.matches(south, edge, top, bottom, terrain)) continue;
        const std::uint32_t h =
            cellHash(cell, floor) ^ (static_cast<std::uint32_t>(level) * 0x9E3779B9u);
        return rule.tiles[h % rule.tiles.size()];
    }
    return (south ? style.southCliff : style.eastCliff)[static_cast<int>(edge)];
}

namespace {
std::uint32_t variantHash(glm::ivec2 cell, int floor, std::uint32_t seed) {
    // A small integer mix (the same on every platform).
    std::uint32_t h = std::uint32_t(cell.x) * 0x9E3779B1u ^ std::uint32_t(cell.y) * 0x85EBCA77u ^
                      std::uint32_t(floor) * 0xC2B2AE3Du ^ seed;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

TileId generatedTop(const TileMap& map, glm::ivec2 cell, int floor, const TerrainStyle& style) {
    const auto terrain = map.terrain(cell, floor);
    const auto* variants = terrain < style.tops.size() ? &style.tops[terrain] : nullptr;
    if (!style.transitions.empty() && map.shape(cell, floor) == CellShape::Full) {
        // Sample the map once, including across chunk boundaries. The second four
        // directions are the corners between each edge and the next clockwise edge.
        constexpr glm::ivec2 offsets[] = {{0, -1}, {1, 0}, {0, 1},  {-1, 0},
                                          {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
        std::uint8_t masks[256]{};
        const auto height = map.level(cell, floor);
        for (unsigned i = 0; i < 8; ++i) {
            const auto c = cell + offsets[i];
            if (map.level(c, floor) != height || map.shape(c, floor) != CellShape::Full) continue;
            auto& mask = masks[map.terrain(c, floor)];
            // Do not count a corner already covered by either adjoining edge.
            if (i >= 4 && (mask & ((1u << (i - 4)) | (1u << ((i - 3) % 4))))) continue;
            mask |= static_cast<std::uint8_t>(1u << i);
        }
        int best = 0;
        for (const auto& rule : style.transitions) {
            if (rule.from != terrain || rule.to < 0 || rule.to > 255 || rule.tiles.empty())
                continue;
            const unsigned required = rule.edges | (rule.corners << 4);
            if ((masks[rule.to] & required) != required) continue;
            const int score = std::popcount(required);
            if (score <= best) continue;
            best = score;
            variants = &rule.tiles;
        }
    }
    if (!variants || variants->empty()) return kNoTile;
    if (variants->size() == 1) return variants->front();
    const auto weight = [&](TileId id) {
        const auto* draw = style.draw(id);
        return draw ? draw->topWeight : 1;
    };
    std::uint64_t total = 0;
    for (TileId id : *variants) total += static_cast<std::uint64_t>(weight(id));
    if (!total) return kNoTile;
    auto pick = variantHash(cell, floor, style.terrainSeed) % total;
    for (TileId id : *variants) {
        const auto count = static_cast<std::uint64_t>(weight(id));
        if (pick < count) return id;
        pick -= count;
    }
    return kNoTile;
}
} // namespace

std::uint32_t cellHash(glm::ivec2 cell, int floor) {
    return variantHash(cell, floor, 0);
}

std::optional<float> surfaceZ(const TileMap& map, glm::ivec2 cell, glm::vec2 xy, int floor) {
    const std::uint8_t h = map.level(cell, floor);
    if (h == kHole) return std::nullopt;
    const float T = float(map.tileSize());
    const float L = float(map.levelHeight());
    // Position inside the cell, 0..1 from west to east and from north to south.
    const float u = std::clamp((xy.x - float(cell.x) * T) / T, 0.0f, 1.0f);
    const float v = std::clamp((xy.y - float(cell.y) * T) / T, 0.0f, 1.0f);
    const std::array<int, 4> c = cornerLevels(map.shape(cell, floor), int(h));
    const float north = float(c[kNW]) + (float(c[kNE]) - float(c[kNW])) * u;
    const float south = float(c[kSW]) + (float(c[kSE]) - float(c[kSW])) * u;
    return (north + (south - north) * v) * L;
}

bool hasFaceRow(const TileMap& map, glm::ivec2 cell, int level, Facing facing, int floor) {
    const SideLevels s = faceSide(map, cell, facing, floor);
    if (s.hole() || level >= flatTop(s) || level < 0) return false;
    return levelBelow(map, cell, facing, floor) <= level;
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
                const CellShape shape = map.shape(cell, floor);
                if (sloped(shape)) {
                    const TileId tile = slopeTile(style, shape);
                    if (tile == kNoTile) continue;
                    const std::array<int, 4> c = cornerLevels(shape, int(h));
                    const float x0 = float(cx * T), x1 = float((cx + 1) * T);
                    const float yN = float(cy * T), yS = float((cy + 1) * T);
                    const glm::vec3 corners[4] = {{x0, yN, float(c[kNW] * L)},
                                                  {x1, yN, float(c[kNE] * L)},
                                                  {x0, yS, float(c[kSW] * L)},
                                                  {x1, yS, float(c[kSE] * L)}};
                    const auto plane = planeThrough(corners[kNW], corners[kNE], corners[kSW]);
                    // Seen edge-on (a slope rising toward the camera as steeply as the view,
                    // L/T = 1 south or east): no pixels; its sides are faces.
                    if (!plane) continue;
                    float top = project(corners[0]).y, bottom = top;
                    for (const glm::vec3& p : corners) {
                        top = std::min(top, project(p).y);
                        bottom = std::max(bottom, project(p).y);
                    }
                    TerrainQuad q{.pos = {(cx - cy - 1) * T, int(top)},
                                  .size = {2 * T, int(bottom - top)},
                                  .tile = tile,
                                  .surface = TerrainSurface::Slope,
                                  .plane = *plane,
                                  .cell = cell,
                                  .floor = floor,
                                  .level = int(h)};
                    include(g, q, empty);
                    g.quads.push_back(q);
                    continue;
                }
                TileId tile = map.topTile(cell, floor); // a Ground tile from the map wins
                if (tile == kNoTile) tile = generatedTop(map, cell, floor, style);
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
            for (int cy = first.y; cy < first.y + count.y; ++cy) {
                for (int cx = first.x; cx < first.x + count.x; ++cx) {
                    const glm::ivec2 cell{cx, cy};
                    const SideLevels own = faceSide(map, cell, facing, floor);
                    if (own.hole()) continue;
                    const int below = levelBelow(map, cell, facing, floor);
                    const int x = south ? (cx - cy - 1) * T : (cx - cy) * T;
                    const TileId painted = map.faceTile(cell, south, floor);
                    const auto face = [&](int level, TileId tile, CliffEdge edge) {
                        if (painted != kNoTile) tile = painted; // a CliffFace tile wins
                        if (tile == kNoTile) return;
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
                    };
                    // A sloped side stands on a triangle on its lower level.
                    if (own.slopedSide() && below <= own.low()) {
                        face(own.low(), rampSideTile(style, map.shape(cell, floor), facing),
                             CliffEdge::Single);
                    }
                    const int topRow = flatTop(own) - 1;
                    const int terrain = map.terrain(cell, floor);
                    for (int level = topRow; level >= below; --level) {
                        const bool l = hasFaceRow(map, cell + left, level, facing, floor);
                        const bool r = hasFaceRow(map, cell - left, level, facing, floor);
                        const CliffEdge edge = l && r ? CliffEdge::Middle
                                               : r    ? CliffEdge::Left
                                               : l    ? CliffEdge::Right
                                                      : CliffEdge::Single;
                        face(level,
                             cliffTile(style, south, edge, level == topRow, level == below, terrain,
                                       cell, floor, level),
                             edge);
                    }
                }
            }
        }
    }
    // 3. Decor tiles on the chunk's cells, in map order.
    for (const DecorTile& d : map.decor()) {
        if (map.chunkOf(d.cell) != chunk || d.tile == kNoTile) continue;
        const TerrainStyle::TileDraw* info = style.draw(d.tile);
        if (info == nullptr || info->size.x <= 0 || info->size.y <= 0) continue;
        const std::uint8_t h = map.level(d.cell, d.floor);
        if (h == kHole) continue;
        const float z = float(h) * float(L) + d.zOffset;
        const int cx = d.cell.x;
        const int cy = d.cell.y;
        // Tiled draws a tile with its image's bottom-left corner at the cell diamond's left
        // corner's x and bottom corner's y.
        const glm::ivec2 bottomLeft{(cx - cy - 1) * T, (cx + cy + 2) * T / 2 - int(std::floor(z))};
        TerrainQuad q{.pos = bottomLeft - glm::ivec2(0, info->size.y) + info->offset,
                      .size = info->size,
                      .tile = d.tile,
                      .cell = d.cell,
                      .floor = d.floor,
                      .level = int(h)};
        // A billboard stands on the ground point under its image's bottom centre, as Tiled shows
        // it (a tileset offset of (T − w/2, −T/2) puts it on the cell's centre).
        const float sx = float(q.pos.x) + float(info->size.x) / 2.0f;
        const float sy = float(q.pos.y + info->size.y) + z;
        const glm::vec3 foot{(sx + 2.0f * sy) / 2.0f, (2.0f * sy - sx) / 2.0f, z};
        switch (d.surface) {
        case DecorSurface::Flat:
            q.surface = TerrainSurface::Top;
            q.plane = flatPlane(z);
            break;
        case DecorSurface::South:
            q.surface = TerrainSurface::SouthFace;
            q.plane = southFacePlane(float((cy + 1) * T));
            break;
        case DecorSurface::East:
            q.surface = TerrainSurface::EastFace;
            q.plane = eastFacePlane(float((cx + 1) * T));
            break;
        case DecorSurface::Billboard:
            q.surface = TerrainSurface::Billboard;
            q.plane = billboardPlaneAtFoot(foot);
            break;
        }
        q.flipX = d.flipX;
        include(g, q, empty);
        g.quads.push_back(q);
    }
    // 4. Ground cover (§11, M8.3): each cover cell scatters items from its set with a random
    //    stream seeded by the cell, its floor and the style's seed, so the meadow is the same on
    //    every run and platform. Items stand as billboards on the surface at their foot.
    for (const CoverCell& c : map.cover()) {
        if (map.chunkOf(c.cell) != chunk || c.set >= style.coverSets.size()) continue;
        const TerrainStyle::CoverSet& set = style.coverSets[c.set];
        float total = 0.0f;
        for (const auto& item : set.items) total += std::max(item.weight, 0.0f);
        if (total <= 0.0f || c.density <= 0.0f) continue;
        const std::uint32_t h = cellHash(c.cell, c.floor);
        Rng rng(splitMix64(std::uint64_t(h) << 32 | style.coverSeed), 0x6f62736b75726e65ULL);
        const float whole = std::floor(c.density);
        int items = static_cast<int>(whole);
        if (rng.nextFloat() < c.density - whole) ++items;
        for (int i = 0; i < items; ++i) {
            float pick = rng.nextFloat() * total;
            const TerrainStyle::CoverItem* item = &set.items.back();
            for (const auto& it : set.items) {
                pick -= std::max(it.weight, 0.0f);
                if (pick < 0.0f) {
                    item = &it;
                    break;
                }
            }
            const glm::vec2 xy{(float(c.cell.x) + rng.uniform(0.05f, 0.95f)) * float(T),
                               (float(c.cell.y) + rng.uniform(0.05f, 0.95f)) * float(T)};
            const bool flip = rng.chance(0.5f);
            const TerrainStyle::TileDraw* info = style.draw(item->tile);
            if (info == nullptr || info->size.x <= 0 || info->size.y <= 0) continue;
            const auto z = surfaceZ(map, c.cell, xy, c.floor);
            if (!z) continue;
            const glm::vec3 foot{xy, *z};
            const glm::ivec2 s = snapToPixel(foot);
            TerrainQuad q{.pos = {s.x - info->size.x / 2, s.y - info->size.y},
                          .size = info->size,
                          .tile = item->tile,
                          .surface = TerrainSurface::Billboard,
                          .plane = billboardPlaneAtFoot(foot),
                          .cell = c.cell,
                          .floor = c.floor,
                          .level = int(map.level(c.cell, c.floor))};
            q.flipX = flip;
            q.sway = item->sway;
            q.bend = item->bend;
            include(g, q, empty);
            g.quads.push_back(q);
        }
    }
    // Tile animation for every quad whose tile has frames, and the water material (M8.5).
    for (TerrainQuad& q : g.quads) {
        const TerrainStyle::TileDraw* info = style.draw(q.tile);
        if (info == nullptr) continue;
        if (info->frames > 1) {
            q.animFrames = info->frames;
            q.animMs = info->frameMs;
        }
        q.water = info->water;
        q.cycle = info->cycle;
        q.reveal = info->reveal;
    }
    return g;
}

} // namespace obskur::world
