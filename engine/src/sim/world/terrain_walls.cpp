#include "sim/world/terrain_walls.hpp"

#include "sim/world/terrain_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace obskur::world {

namespace {

// One measured piece of an edge: along `axis` (0: a vertical line x = line, pieces run in y;
// 1: a horizontal line y = line, pieces run in x), covering [start, end).
struct Piece {
    int axis;
    int line;
    int start;
    int end;
    float zBottom;
    float zTop;
    bool ledge;
};

constexpr float kSameHeight = 0.5f;

// The surface of `cell` on `floor` at xy, or nothing for a hole or outside the map.
std::optional<float> surfaceAt(const TileMap& map, glm::ivec2 cell, glm::vec2 xy, int floor) {
    if (!map.contains(cell)) return std::nullopt;
    return surfaceZ(map, cell, xy, floor);
}

// Whether any floor of `cell` has a surface within kSameHeight of z at xy.
bool continuesAt(const TileMap& map, glm::ivec2 cell, glm::vec2 xy, float z) {
    for (int f = 0; f < map.floorCount(); ++f) {
        const auto s = surfaceAt(map, cell, xy, f);
        if (s && std::fabs(*s - z) < kSameHeight) return true;
    }
    return false;
}

} // namespace

int supportFloor(const TileMap& map, glm::vec3 foot) {
    const float t = float(map.tileSize());
    if (!(foot.x >= 0 && foot.y >= 0 && foot.x < float(map.size().x) * t &&
          foot.y < float(map.size().y) * t))
        return -1;
    const glm::ivec2 cell(glm::vec2(foot) / t);
    int floor = -1;
    float best = 0;
    for (int f = 0; f < map.floorCount(); ++f) {
        const auto z = surfaceZ(map, cell, glm::vec2(foot), f);
        if (z && *z <= foot.z + .01f && (floor < 0 || *z > best)) {
            floor = f;
            best = *z;
        }
    }
    return floor;
}

std::optional<float> ceilingZ(const TileMap& map, glm::vec3 foot, float stepUp) {
    if (map.floorCount() < 2) return std::nullopt;
    const glm::vec2 xy(foot);
    const auto scaled = xy / float(map.tileSize());
    if (!(scaled.x >= 0 && scaled.y >= 0 && scaled.x < float(map.size().x) &&
          scaled.y < float(map.size().y)))
        return std::nullopt;
    const glm::ivec2 cell(scaled);
    std::optional<float> lowest;
    for (int f = 1; f < map.floorCount(); ++f) {
        const auto z = surfaceAt(map, cell, xy, f);
        if (!z || *z <= foot.z + stepUp) continue;
        const auto under = *z - deckThickness(map);
        if (!lowest || under < *lowest) lowest = under;
    }
    return lowest;
}

std::optional<float> groundZ(const TileMap& map, glm::vec2 xy, float maxZ) {
    const float T = static_cast<float>(map.tileSize());
    const glm::ivec2 cell{static_cast<int>(std::floor(xy.x / T)),
                          static_cast<int>(std::floor(xy.y / T))};
    std::optional<float> best;
    for (int f = 0; f < map.floorCount(); ++f) {
        const auto s = surfaceAt(map, cell, xy, f);
        if (s && *s <= maxZ && (!best || *s > *best)) best = s;
    }
    return best;
}

std::vector<WallSegment> buildChunkWalls(const TileMap& map, glm::ivec2 chunk) {
    const int T = map.tileSize();
    const glm::ivec2 first = map.chunkFirstCell(chunk);
    const glm::ivec2 count = map.chunkCellCount(chunk);
    const float deck = deckThickness(map);
    std::vector<Piece> pieces;

    // Measures the edge between cells `a` and `b` on `floor`, which meet along a line of the given
    // axis at world coordinate `line`, from `from` to `from + T`.
    const auto edge = [&](glm::ivec2 a, glm::ivec2 b, int axis, int line, int from, int floor) {
        const bool boundary = !map.contains(a) || !map.contains(b);
        if (boundary && floor > 0) return;
        for (int s = from; s < from + T; s += kWallStep) {
            const float mid = static_cast<float>(s) + 0.5f * static_cast<float>(kWallStep);
            const float l = static_cast<float>(line);
            // Sampled on the edge itself: surfaceZ clamps into each cell, so each side reads its
            // own surface's height at the edge.
            const glm::vec2 p = axis == 0 ? glm::vec2{l, mid} : glm::vec2{mid, l};
            const int end = std::min(s + kWallStep, from + T);
            if (boundary) {
                pieces.push_back({axis, line, s, end, -kUnboundedZ, kUnboundedZ, false});
                continue;
            }
            std::optional<float> ha = surfaceAt(map, a, p, floor);
            std::optional<float> hb = surfaceAt(map, b, p, floor);
            if (floor == 0) {
                ha = ha.value_or(0.0f);
                hb = hb.value_or(0.0f);
            }
            if (!ha && !hb) continue;
            if (ha && hb) {
                if (std::fabs(*ha - *hb) < kSameHeight) continue;
                const float lo = std::min(*ha, *hb);
                const float hi = std::max(*ha, *hb);
                const glm::ivec2 low = *ha < *hb ? a : b;
                pieces.push_back({axis, line, s, end, lo, hi, !continuesAt(map, low, p, hi)});
                continue;
            }
            // An upper-floor deck next to a hole of its floor: a ledge under the deck's edge.
            const float top = ha ? *ha : *hb;
            const glm::ivec2 open = ha ? b : a;
            if (continuesAt(map, open, p, top)) continue; // another floor carries on
            pieces.push_back({axis, line, s, end, top - deck, top, true});
        }
    };

    for (int f = 0; f < map.floorCount(); ++f) {
        for (int cy = first.y; cy < first.y + count.y; ++cy) {
            for (int cx = first.x; cx < first.x + count.x; ++cx) {
                const glm::ivec2 c{cx, cy};
                edge(c, c + glm::ivec2{1, 0}, 0, (cx + 1) * T, cy * T, f); // east edge
                edge(c, c + glm::ivec2{0, 1}, 1, (cy + 1) * T, cx * T, f); // south edge
                if (cx == 0) edge(c + glm::ivec2{-1, 0}, c, 0, 0, cy * T, f); // map's west side
                if (cy == 0) edge(c + glm::ivec2{0, -1}, c, 1, 0, cx * T, f); // map's north side
            }
        }
    }

    std::sort(pieces.begin(), pieces.end(), [](const Piece& p, const Piece& q) {
        return std::tie(p.axis, p.line, p.zBottom, p.zTop, p.ledge, p.start) <
               std::tie(q.axis, q.line, q.zBottom, q.zTop, q.ledge, q.start);
    });
    std::vector<WallSegment> walls;
    for (std::size_t i = 0; i < pieces.size();) {
        Piece run = pieces[i++];
        while (i < pieces.size() && pieces[i].axis == run.axis && pieces[i].line == run.line &&
               pieces[i].zBottom == run.zBottom && pieces[i].zTop == run.zTop &&
               pieces[i].ledge == run.ledge && pieces[i].start == run.end) {
            run.end = pieces[i++].end;
        }
        const auto line = static_cast<float>(run.line);
        const auto s = static_cast<float>(run.start);
        const auto e = static_cast<float>(run.end);
        WallSegment w;
        w.a = run.axis == 0 ? glm::vec2{line, s} : glm::vec2{s, line};
        w.b = run.axis == 0 ? glm::vec2{line, e} : glm::vec2{e, line};
        w.zBottom = run.zBottom;
        w.zTop = run.zTop;
        w.ledge = run.ledge;
        walls.push_back(w);
    }
    return walls;
}

} // namespace obskur::world
