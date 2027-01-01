#include "rpg/ai/nav_grid.hpp"

#include "sim/world/terrain_geometry.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>

namespace obskur::rpg {

namespace {

constexpr float kEps = 1.0e-4f;

float cross2(glm::vec2 a, glm::vec2 b) {
    return a.x * b.y - a.y * b.x;
}

// Distance from p to the segment a → b.
float segmentDistance(glm::vec2 p, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 ab = b - a;
    const float len2 = glm::dot(ab, ab);
    const float t = len2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return glm::length(p - (a + ab * t));
}

// Whether the segments p0 → p1 and q0 → q1 cross or touch.
bool segmentsCross(glm::vec2 p0, glm::vec2 p1, glm::vec2 q0, glm::vec2 q1) {
    const glm::vec2 r = p1 - p0;
    const glm::vec2 s = q1 - q0;
    const float denom = cross2(r, s);
    const glm::vec2 qp = q0 - p0;
    if (std::fabs(denom) < kEps) {
        // Parallel: crossing only when collinear and overlapping.
        if (std::fabs(cross2(qp, r)) > kEps) return false;
        const float rr = glm::dot(r, r);
        if (rr <= 0.0f) return false;
        const float t0 = glm::dot(qp, r) / rr;
        const float t1 = t0 + glm::dot(s, r) / rr;
        return std::max(t0, t1) >= 0.0f && std::min(t0, t1) <= 1.0f;
    }
    const float t = cross2(qp, s) / denom;
    const float u = cross2(qp, r) / denom;
    return t >= -kEps && t <= 1.0f + kEps && u >= -kEps && u <= 1.0f + kEps;
}

// The obstacle part of the §8.2 contact rule: the wall is solid inside the agent's extent.
bool obstructs(const NavAgent& agent, const world::WallSegment& w, float z) {
    return w.zTop > z + agent.stepUp && w.zBottom < z + agent.height;
}

// Whether the agent standing at z keeps clear of the wall: an obstacle, or a floor edge it
// stands on whose drop is more than a step.
bool crowds(const NavAgent& agent, const world::WallSegment& w, float z) {
    if (obstructs(agent, w, z)) return true;
    return w.ledge && std::fabs(w.zTop - z) <= agent.stepUp && w.zTop - w.zBottom > agent.stepUp;
}

// Orthogonal parts of the diagonal directions 4..7 (indices into kNavDirs).
constexpr int kDiagParts[4][2] = {{0, 1}, {2, 1}, {2, 3}, {0, 3}};

} // namespace

NavGrid NavGrid::build(const world::TileMap& map, std::span<const world::WallSegment> colliders,
                       const NavAgent& agent) {
    NavGrid g;
    g.agent_ = agent;
    g.size_ = map.size();
    g.floors_ = map.floorCount();
    g.tileSize_ = map.tileSize();
    g.chunkSize_ = map.chunkSize();
    g.deck_ = world::deckThickness(map);
    g.chunks_ = map.chunkCount();
    g.nodes_.assign(static_cast<std::size_t>(g.floors_) * static_cast<std::size_t>(g.size_.x) *
                        static_cast<std::size_t>(g.size_.y),
                    Node{});
    g.terrainWalls_.assign(static_cast<std::size_t>(g.chunks_.x * g.chunks_.y), {});
    for (int cy = 0; cy < g.chunks_.y; ++cy) {
        for (int cx = 0; cx < g.chunks_.x; ++cx) g.buildWalls(map, {cx, cy});
    }
    g.colliders_.assign(colliders.begin(), colliders.end());
    g.bucketColliders();
    g.computeRegion(map, {0, 0}, g.size_);
    return g;
}

void NavGrid::buildWalls(const world::TileMap& map, glm::ivec2 chunk) {
    terrainWalls_[static_cast<std::size_t>(chunk.y * chunks_.x + chunk.x)] =
        world::buildChunkWalls(map, chunk);
}

void NavGrid::bucketColliders() {
    colliderBuckets_.assign(static_cast<std::size_t>(chunks_.x * chunks_.y), {});
    const float span = static_cast<float>(chunkSize_ * tileSize_);
    for (std::uint32_t i = 0; i < colliders_.size(); ++i) {
        const world::WallSegment& w = colliders_[i];
        const glm::vec2 lo = glm::min(w.a, w.b);
        const glm::vec2 hi = glm::max(w.a, w.b);
        const int x0 = std::clamp(static_cast<int>(std::floor(lo.x / span)), 0, chunks_.x - 1);
        const int y0 = std::clamp(static_cast<int>(std::floor(lo.y / span)), 0, chunks_.y - 1);
        const int x1 = std::clamp(static_cast<int>(std::floor(hi.x / span)), 0, chunks_.x - 1);
        const int y1 = std::clamp(static_cast<int>(std::floor(hi.y / span)), 0, chunks_.y - 1);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                colliderBuckets_[static_cast<std::size_t>(y * chunks_.x + x)].push_back(i);
            }
        }
    }
}

template <class F>
void NavGrid::forEachWall(glm::vec2 lo, glm::vec2 hi, F&& f) const {
    const float span = static_cast<float>(chunkSize_ * tileSize_);
    // A chunk's terrain walls lie on its cells' east and south edges, which may be on the next
    // chunk's border, so one chunk of margin finds them all.
    const int x0 = std::max(static_cast<int>(std::floor(lo.x / span)) - 1, 0);
    const int y0 = std::max(static_cast<int>(std::floor(lo.y / span)) - 1, 0);
    const int x1 = std::min(static_cast<int>(std::floor(hi.x / span)) + 1, chunks_.x - 1);
    const int y1 = std::min(static_cast<int>(std::floor(hi.y / span)) + 1, chunks_.y - 1);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto k = static_cast<std::size_t>(y * chunks_.x + x);
            for (const world::WallSegment& w : terrainWalls_[k]) f(w);
            for (const std::uint32_t i : colliderBuckets_[k]) f(colliders_[i]);
        }
    }
}

bool NavGrid::blockedAt(glm::vec2 a, glm::vec2 b, float z) const {
    bool blocked = false;
    forEachWall(glm::min(a, b), glm::max(a, b), [&](const world::WallSegment& w) {
        if (!blocked && obstructs(agent_, w, z) && segmentsCross(a, b, w.a, w.b)) blocked = true;
    });
    return blocked;
}

void NavGrid::computeNode(const world::TileMap& map, const NavCell& n) {
    Node& node = this->node(n);
    const float T = static_cast<float>(tileSize_);
    const glm::vec2 c = (glm::vec2(n.cell) + 0.5f) * T;
    const auto s = world::surfaceZ(map, n.cell, c, n.floor);
    node.surface = s.has_value();
    node.z = s.value_or(0.0f);
    node.walkable = false;
    std::fill(std::begin(node.to), std::end(node.to), std::int8_t{-1});
    if (!node.surface) return;
    const float z = node.z;

    // Head room under the other floors' decks.
    for (int f = 0; f < floors_; ++f) {
        if (f == n.floor) continue;
        const auto o = world::surfaceZ(map, n.cell, c, f);
        if (o && *o > z + agent_.stepUp && *o - deck_ < z + agent_.height) return;
    }
    // Clearance from walls.
    const glm::vec2 r{agent_.radius, agent_.radius};
    bool clear = true;
    forEachWall(c - r, c + r, [&](const world::WallSegment& w) {
        if (clear && crowds(agent_, w, z) && segmentDistance(c, w.a, w.b) < agent_.radius - kEps) {
            clear = false;
        }
    });
    node.walkable = clear;
}

void NavGrid::computeMoves(const world::TileMap& map, const NavCell& n) {
    Node& a = node(n);
    std::fill(std::begin(a.to), std::end(a.to), std::int8_t{-1});
    if (!a.walkable) return;
    const float T = static_cast<float>(tileSize_);
    const glm::vec2 ca = (glm::vec2(n.cell) + 0.5f) * T;
    for (int d = 0; d < 4; ++d) {
        const glm::ivec2 dir = kNavDirs[d];
        const glm::ivec2 cell = n.cell + dir;
        if (cell.x < 0 || cell.y < 0 || cell.x >= size_.x || cell.y >= size_.y) continue;
        const glm::vec2 cb = (glm::vec2(cell) + 0.5f) * T;
        // The shared edge, sampled across its length.
        const glm::vec2 mid = (ca + cb) * 0.5f;
        const glm::vec2 along{static_cast<float>(dir.y), static_cast<float>(dir.x)};
        float bestGap = 0.0f;
        int best = -1;
        for (int f = 0; f < floors_; ++f) {
            const Node& b = node(NavCell{cell, f});
            if (!b.walkable) continue;
            bool meets = true;
            for (const float t : {-0.375f, 0.0f, 0.375f}) {
                const glm::vec2 p = mid + along * (t * T);
                const auto za = world::surfaceZ(map, n.cell, p, n.floor);
                const auto zb = world::surfaceZ(map, cell, p, f);
                if (!za || !zb || std::fabs(*za - *zb) > agent_.stepUp + kEps) {
                    meets = false;
                    break;
                }
            }
            if (!meets) continue;
            // Level neighbours share a clearance test. On a slope a wall may
            // obstruct just one end, so still check both standing heights.
            if (blockedAt(ca, cb, a.z) || (a.z != b.z && blockedAt(ca, cb, b.z))) continue;
            const float gap = std::fabs(b.z - a.z);
            if (best < 0 || gap < bestGap) {
                best = f;
                bestGap = gap;
            }
        }
        a.to[d] = static_cast<std::int8_t>(best);
    }
}

void NavGrid::computeRegion(const world::TileMap& map, glm::ivec2 first, glm::ivec2 end) {
    first = glm::max(first, glm::ivec2{0, 0});
    end = glm::min(end, size_);
    const auto each = [&](auto&& f) {
        for (int fl = 0; fl < floors_; ++fl) {
            for (int y = first.y; y < end.y; ++y) {
                for (int x = first.x; x < end.x; ++x) f(NavCell{{x, y}, fl});
            }
        }
    };
    each([&](const NavCell& n) { computeNode(map, n); });
    each([&](const NavCell& n) { computeMoves(map, n); });
    // Diagonals: both orthogonal detours must reach the same node.
    each([&](const NavCell& n) {
        Node& a = node(n);
        if (!a.walkable) return;
        for (int d = 4; d < 8; ++d) {
            const int p = kDiagParts[d - 4][0];
            const int q = kDiagParts[d - 4][1];
            const int fp = a.to[p];
            const int fq = a.to[q];
            a.to[d] = -1;
            if (fp < 0 || fq < 0) continue;
            const int viaP = node(NavCell{n.cell + kNavDirs[p], fp}).to[q];
            const int viaQ = node(NavCell{n.cell + kNavDirs[q], fq}).to[p];
            if (viaP >= 0 && viaP == viaQ) a.to[d] = static_cast<std::int8_t>(viaP);
        }
    });
}

void NavGrid::rebuildChunk(const world::TileMap& map, glm::ivec2 chunk) {
    if (chunk.x < 0 || chunk.y < 0 || chunk.x >= chunks_.x || chunk.y >= chunks_.y) return;
    // The chunk's edit changes walls owned by it and by its west and north neighbours.
    for (int dy = -1; dy <= 0; ++dy) {
        for (int dx = -1; dx <= 0; ++dx) {
            const glm::ivec2 c = chunk + glm::ivec2{dx, dy};
            if (c.x >= 0 && c.y >= 0) buildWalls(map, c);
        }
    }
    const int margin =
        static_cast<int>(std::ceil(agent_.radius / static_cast<float>(tileSize_))) + 1;
    const glm::ivec2 first = chunk * chunkSize_;
    const glm::ivec2 end = first + glm::ivec2{chunkSize_, chunkSize_};
    computeRegion(map, first - margin, end + margin);
}

std::optional<float> NavGrid::z(const NavCell& n) const {
    if (!contains(n) || !node(n).surface) return std::nullopt;
    return node(n).z;
}

glm::vec3 NavGrid::point(const NavCell& n) const {
    const float T = static_cast<float>(tileSize_);
    const float zz = contains(n) ? node(n).z : 0.0f;
    return {(static_cast<float>(n.cell.x) + 0.5f) * T, (static_cast<float>(n.cell.y) + 0.5f) * T,
            zz};
}

std::optional<NavCell> NavGrid::locate(glm::vec3 pos) const {
    const float T = static_cast<float>(tileSize_);
    const glm::ivec2 cell{static_cast<int>(std::floor(pos.x / T)),
                          static_cast<int>(std::floor(pos.y / T))};
    std::optional<NavCell> best;
    float bestGap = 0.0f;
    for (int f = 0; f < floors_; ++f) {
        const NavCell n{cell, f};
        if (!contains(n) || !node(n).surface) continue;
        const float gap = std::fabs(node(n).z - pos.z);
        if (!best || gap < bestGap) {
            best = n;
            bestGap = gap;
        }
    }
    return best;
}

float NavGrid::moveCost(const NavCell& a, const NavCell& b) const {
    return glm::length(point(b) - point(a));
}

float NavGrid::linkCost(const NavLink& l) const {
    const glm::vec3 d = point(l.to) - point(l.from);
    if (l.cost <= 0.0f) return glm::length(d);
    return std::max(l.cost, glm::length(glm::vec2(d)));
}

void NavGrid::addLink(const NavLink& link) {
    if (!contains(link.from) || !contains(link.to)) return;
    const auto i = static_cast<std::uint32_t>(links_.size());
    links_.push_back(link);
    node(link.from).links.push_back(i);
    if (link.twoWay) node(link.to).links.push_back(i);
}

std::string NavGrid::debugString(int floor) const {
    std::string out;
    if (floor < 0 || floor >= floors_) return out;
    for (int y = 0; y < size_.y; ++y) {
        for (int x = 0; x < size_.x; ++x) {
            const Node& n = node(NavCell{{x, y}, floor});
            out += !n.surface ? ' ' : (n.walkable ? '.' : '#');
        }
        out += '\n';
    }
    return out;
}

} // namespace obskur::rpg
