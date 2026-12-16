#pragma once

// Pathfinding over the navigation grid (ARCHITECTURE.md §15.7, roadmap M13.2).
//
// PathSearch is a resumable A*: run() expands at most a given number of nodes and can be called
// again next step. The heuristic is the octile distance in xy, exact for grid moves on flat
// ground and a lower bound everywhere (moves cost their 3D length, links at least their
// horizontal span), so the paths are optimal.
//
// smoothPath() string-pulls a cell path into waypoints: from each waypoint it goes straight for
// as long as the cells under the straight line connect by grid moves on the way (a line walk
// that follows floors up ramps and across bridges), keeping the ends of authored links.
//
// PathService queues requests and spends a fixed node budget per step (§19: ≤ 0.5 ms per step on
// a 128×128 map), finishing searches over several steps when needed. Found paths are cached by
// (start node, goal node), so agents that ask the same thing share one result.
//
// FlowField is a Dijkstra from one target over the reversed grid: every node reached knows its
// cost to the target and the next node on an optimal path, so any number of agents can head for
// the target without a search each (a horde toward the player).

#include "rpg/ai/nav_grid.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace obskur::rpg {

struct NavPath {
    std::vector<NavCell> cells; // every node from start to goal
    std::vector<glm::vec3> points; // the smoothed waypoints, start and goal included
    float cost = 0.0f;
};

class PathSearch {
public:
    enum class State : std::uint8_t { Idle, Running, Found, Failed };

    void start(const NavGrid& grid, NavCell from, NavCell to);
    // Expands at most maxExpansions nodes (0: no limit). Adds the count to `used`.
    State run(int maxExpansions, int& used);
    State state() const { return state_; }
    // The path once Found.
    std::vector<NavCell> cells() const;
    float cost() const { return cost_; }

private:
    struct Open {
        float f;
        std::uint32_t node;
    };
    float heuristic(std::uint32_t node) const;

    const NavGrid* grid_ = nullptr;
    State state_ = State::Idle;
    std::uint32_t from_ = 0;
    std::uint32_t goal_ = 0;
    std::uint32_t stamp_ = 0;
    float cost_ = 0.0f;
    std::vector<float> g_;
    std::vector<std::uint32_t> parent_;
    std::vector<std::uint32_t> seen_; // stamp_ when g_ and parent_ are valid
    std::vector<std::uint32_t> closed_; // stamp_ when closed
    std::vector<Open> open_; // a binary heap
};

// One-shot search with no budget; nothing when the goal cannot be reached.
std::optional<NavPath> findPath(const NavGrid& grid, NavCell from, NavCell to);

// The straight-line walk from a to b: whether every cell under the line connects to the next by
// a grid move, arriving at b.
bool walkableLine(const NavGrid& grid, NavCell a, NavCell b);

// String-pulls a path of adjacent cells (or authored link hops) into waypoints.
std::vector<glm::vec3> smoothPath(const NavGrid& grid, const std::vector<NavCell>& cells);

enum class PathStatus : std::uint8_t { Unknown, Pending, Found, Failed };

using PathRequestId = std::uint32_t; // 0 is never a request

class PathService {
public:
    // The default budget keeps a step well under 0.5 ms on desktop hardware (see the
    // benchmark test).
    static constexpr int kDefaultBudget = 1000;

    explicit PathService(const NavGrid& grid, int expansionsPerStep = kDefaultBudget,
                         std::size_t cacheSize = 64);

    // Queues a search between the nodes under two world positions. A cached path answers at once.
    PathRequestId request(glm::vec3 from, glm::vec3 to);
    PathRequestId request(NavCell from, NavCell to);
    PathStatus status(PathRequestId id) const;
    // The path of a Found request.
    std::shared_ptr<const NavPath> path(PathRequestId id) const;
    // Forgets a request (cancels it while pending).
    void release(PathRequestId id);

    // Runs pending searches with the step's budget.
    void step();
    // Call after the grid changes: clears the cache and restarts pending searches.
    void invalidate();

    int budget() const { return budget_; }
    int lastExpansions() const { return lastExpansions_; }
    std::size_t pending() const { return queue_.size(); }
    std::uint64_t cacheHits() const { return cacheHits_; }

private:
    struct Entry {
        NavCell from;
        NavCell to;
        PathStatus status = PathStatus::Pending;
        std::shared_ptr<const NavPath> path;
    };
    struct Cached {
        std::shared_ptr<const NavPath> path;
        std::uint64_t used = 0;
    };
    using Key = std::pair<std::size_t, std::size_t>;
    void finish(Entry& e, PathSearch::State state);

    const NavGrid* grid_;
    int budget_;
    std::size_t cacheSize_;
    PathRequestId next_ = 1;
    std::unordered_map<PathRequestId, Entry> requests_;
    std::deque<PathRequestId> queue_;
    PathRequestId active_ = 0;
    PathSearch search_;
    std::map<Key, Cached> cache_;
    std::uint64_t clock_ = 0;
    std::uint64_t cacheHits_ = 0;
    int lastExpansions_ = 0;
};

class FlowField {
public:
    // Costs up to maxCost from the target; nodes further away are left unreached.
    static FlowField build(const NavGrid& grid, NavCell target,
                           float maxCost = std::numeric_limits<float>::infinity());

    NavCell target() const { return target_; }
    std::optional<float> cost(NavCell n) const;
    // The next node toward the target (nothing at the target or where unreached).
    std::optional<NavCell> next(NavCell n) const;
    // The horizontal direction (unit length) from pos toward the next node of the node under it;
    // zero at the target or where unreached.
    glm::vec2 direction(glm::vec3 pos) const;

private:
    const NavGrid* grid_ = nullptr;
    NavCell target_{};
    std::vector<float> cost_;
    std::vector<std::uint32_t> next_;
};

} // namespace obskur::rpg
