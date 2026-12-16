#pragma once

// The navigation grid (ARCHITECTURE.md §15.7, D21, roadmap M13.1).
//
// Built from the height grid, the map's colliders and an agent size, it is exact and cheap to
// rebuild: one node per cell and floor that has a surface, at the height of the surface under the
// cell's centre. A node is walkable when an agent standing on it has room:
//   - no wall that blocks the agent at that height comes within `radius` of the centre (cliff
//     faces, the drop at a plateau's edge, the map's boundary, collider walls); the drop counts,
//     so agents keep clear of edges they would fall from;
//   - no other floor's deck hangs between stepUp and the agent's height above the surface.
// Two neighbouring nodes (also across floors, where a bridge meets a plateau) connect when the
// surfaces on both sides of their shared edge meet within stepUp all along it (flat ground, ramps
// and stairs along their slope; not cliffs, not a ramp's side) and no wall that blocks the agent
// crosses the line between the centres (the edge of a deck too low to walk under). Diagonal moves
// need both orthogonal detours, so paths never cut a corner.
// Authored links join any two nodes: jumps up and drops down a cliff, ladders.
//
// rebuildChunk() recomputes one chunk after a map edit or hot reload, with the cells around it
// whose clearance or connections it can change. Authored links are kept.

#include "sim/world/terrain_walls.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace obskur::rpg {

// The size of the agents a grid is for (matches their physics Body).
struct NavAgent {
    float radius = 4.0f;
    float height = 24.0f;
    float stepUp = 4.0f;
};

// A node: a cell on a floor.
struct NavCell {
    glm::ivec2 cell{0, 0};
    int floor = 0;
    friend bool operator==(const NavCell&, const NavCell&) = default;
};

enum class NavLinkKind : std::uint8_t { Jump, Drop, Ladder };

// An authored link from one node to another. cost 0: the distance between the two.
struct NavLink {
    NavCell from;
    NavCell to;
    NavLinkKind kind = NavLinkKind::Drop;
    float cost = 0.0f;
    bool twoWay = false;
};

// The eight directions, in this order: E, S, W, N, SE, SW, NW, NE.
inline constexpr glm::ivec2 kNavDirs[8] = {{1, 0}, {0, 1},  {-1, 0},  {0, -1},
                                           {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};

class NavGrid {
public:
    NavGrid() = default;

    // Builds the whole grid. colliders: the map's static collider walls (scene::colliderWalls).
    static NavGrid build(const world::TileMap& map, std::span<const world::WallSegment> colliders,
                         const NavAgent& agent);

    // Recomputes the chunk's nodes and every node whose clearance or connections it touches, from
    // the map as it is now (same size and floors as when built).
    void rebuildChunk(const world::TileMap& map, glm::ivec2 chunk);

    const NavAgent& agent() const { return agent_; }
    glm::ivec2 size() const { return size_; }
    int floorCount() const { return floors_; }
    int tileSize() const { return tileSize_; }

    bool contains(const NavCell& n) const {
        return n.cell.x >= 0 && n.cell.y >= 0 && n.cell.x < size_.x && n.cell.y < size_.y &&
               n.floor >= 0 && n.floor < floors_;
    }
    bool walkable(const NavCell& n) const { return contains(n) && node(n).walkable; }
    // The surface height under the cell's centre; nothing for a hole.
    std::optional<float> z(const NavCell& n) const;
    // The world point an agent stands on at the node: the cell's centre at its surface.
    glm::vec3 point(const NavCell& n) const;

    // The node under a world position (foot point): the floor of its cell whose surface (at the
    // centre) is nearest to pos.z; nothing over a hole on every floor or outside the grid.
    std::optional<NavCell> locate(glm::vec3 pos) const;

    // The walkable neighbours of a node, by grid move or authored link, with the move's cost.
    // f(NavCell to, float cost).
    template <class F>
    void forEachNeighbour(const NavCell& n, F&& f) const {
        if (!walkable(n)) return;
        const Node& a = node(n);
        for (int d = 0; d < 8; ++d) {
            if (a.to[d] < 0) continue;
            const NavCell b{n.cell + kNavDirs[d], a.to[d]};
            f(b, moveCost(n, b));
        }
        for (const std::uint32_t i : a.links) {
            const NavLink& l = links_[i];
            const bool fwd = l.from == n;
            const NavCell& to = fwd ? l.to : l.from;
            if (walkable(to)) f(to, linkCost(l));
        }
    }
    // Whether the grid move from n in direction d (index into kNavDirs) exists; the floor it
    // arrives on, or -1.
    int moveFloor(const NavCell& n, int dir) const { return walkable(n) ? node(n).to[dir] : -1; }

    // Dense node numbering, for searches: floor-major, then rows, then columns.
    std::size_t nodeCount() const { return nodes_.size(); }
    std::size_t indexOf(const NavCell& n) const { return index(n); }
    NavCell cellAt(std::size_t i) const {
        const auto w = static_cast<std::size_t>(size_.x);
        const auto plane = w * static_cast<std::size_t>(size_.y);
        return {{static_cast<int>(i % w), static_cast<int>((i % plane) / w)},
                static_cast<int>(i / plane)};
    }

    // The cost of the grid move a → b (the 3D distance between their points), and of a link:
    // its authored cost, but never less than the horizontal distance it spans, so the distance
    // stays a lower bound for A* (or the 3D distance when it has none).
    float moveCost(const NavCell& a, const NavCell& b) const;
    float linkCost(const NavLink& l) const;

    // Authored links. Links to or from cells outside the grid are ignored.
    void addLink(const NavLink& link);
    const std::vector<NavLink>& links() const { return links_; }

    // One character per cell of a floor, rows north to south: '.' walkable, '#' a surface the
    // agent cannot stand on, ' ' a hole. For tests and the debug overlay.
    std::string debugString(int floor) const;

private:
    struct Node {
        float z = 0.0f;
        bool surface = false;
        bool walkable = false;
        std::int8_t to[8] = {-1, -1, -1, -1, -1, -1, -1, -1}; // target floor per direction
        std::vector<std::uint32_t> links;
    };

    std::size_t index(const NavCell& n) const {
        return (static_cast<std::size_t>(n.floor) * static_cast<std::size_t>(size_.y) +
                static_cast<std::size_t>(n.cell.y)) *
                   static_cast<std::size_t>(size_.x) +
               static_cast<std::size_t>(n.cell.x);
    }
    const Node& node(const NavCell& n) const { return nodes_[index(n)]; }
    Node& node(const NavCell& n) { return nodes_[index(n)]; }

    // Rebuilds the walls of a chunk from the map.
    void buildWalls(const world::TileMap& map, glm::ivec2 chunk);
    void bucketColliders();
    // The walls that may touch the box [lo, hi] (world xy).
    template <class F>
    void forEachWall(glm::vec2 lo, glm::vec2 hi, F&& f) const;
    bool blockedAt(glm::vec2 a, glm::vec2 b, float z) const;
    void computeNode(const world::TileMap& map, const NavCell& n);
    void computeMoves(const world::TileMap& map, const NavCell& n);
    void computeRegion(const world::TileMap& map, glm::ivec2 first, glm::ivec2 end);

    NavAgent agent_{};
    glm::ivec2 size_{0, 0};
    int floors_ = 0;
    int tileSize_ = 16;
    int chunkSize_ = 32;
    float deck_ = 8.0f;
    glm::ivec2 chunks_{0, 0};
    std::vector<Node> nodes_;
    std::vector<std::vector<world::WallSegment>> terrainWalls_; // per chunk
    std::vector<world::WallSegment> colliders_;
    std::vector<std::vector<std::uint32_t>> colliderBuckets_; // per chunk
    std::vector<NavLink> links_;
};

} // namespace obskur::rpg
