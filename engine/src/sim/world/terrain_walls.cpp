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
};

// The surface height of `cell` at xy, holes and the outside of the map as 0.
float heightAt(const TileMap& map, glm::ivec2 cell, glm::vec2 xy) {
    if (!map.contains(cell)) return 0.0f;
    return surfaceZ(map, cell, xy).value_or(0.0f);
}

} // namespace

std::vector<WallSegment> buildChunkWalls(const TileMap& map, glm::ivec2 chunk) {
    const int T = map.tileSize();
    const glm::ivec2 first = map.chunkFirstCell(chunk);
    const glm::ivec2 count = map.chunkCellCount(chunk);
    std::vector<Piece> pieces;

    // Measures the edge between cells `a` and `b`, which meet along a line of the given axis at
    // world coordinate `line`, from `from` to `from + T`.
    const auto edge = [&](glm::ivec2 a, glm::ivec2 b, int axis, int line, int from) {
        const bool boundary = !map.contains(a) || !map.contains(b);
        for (int s = from; s < from + T; s += kWallStep) {
            const float mid = static_cast<float>(s) + 0.5f * static_cast<float>(kWallStep);
            const float l = static_cast<float>(line);
            // Sampled on the edge itself: surfaceZ clamps into each cell, so each side reads its
            // own surface's height at the edge.
            const glm::vec2 p = axis == 0 ? glm::vec2{l, mid} : glm::vec2{mid, l};
            const int end = std::min(s + kWallStep, from + T);
            if (boundary) {
                pieces.push_back({axis, line, s, end, -kUnboundedZ, kUnboundedZ});
                continue;
            }
            const float ha = heightAt(map, a, p);
            const float hb = heightAt(map, b, p);
            if (std::fabs(ha - hb) < 0.5f) continue;
            pieces.push_back({axis, line, s, end, std::min(ha, hb), std::max(ha, hb)});
        }
    };

    for (int cy = first.y; cy < first.y + count.y; ++cy) {
        for (int cx = first.x; cx < first.x + count.x; ++cx) {
            const glm::ivec2 c{cx, cy};
            edge(c, c + glm::ivec2{1, 0}, 0, (cx + 1) * T, cy * T); // east edge
            edge(c, c + glm::ivec2{0, 1}, 1, (cy + 1) * T, cx * T); // south edge
            if (cx == 0) edge(c + glm::ivec2{-1, 0}, c, 0, 0, cy * T); // the map's west side
            if (cy == 0) edge(c + glm::ivec2{0, -1}, c, 1, 0, cx * T); // the map's north side
        }
    }

    std::sort(pieces.begin(), pieces.end(), [](const Piece& p, const Piece& q) {
        return std::tie(p.axis, p.line, p.zBottom, p.zTop, p.start) <
               std::tie(q.axis, q.line, q.zBottom, q.zTop, q.start);
    });
    std::vector<WallSegment> walls;
    for (std::size_t i = 0; i < pieces.size();) {
        Piece run = pieces[i++];
        while (i < pieces.size() && pieces[i].axis == run.axis && pieces[i].line == run.line &&
               pieces[i].zBottom == run.zBottom && pieces[i].zTop == run.zTop &&
               pieces[i].start == run.end) {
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
        walls.push_back(w);
    }
    return walls;
}

} // namespace obskur::world
