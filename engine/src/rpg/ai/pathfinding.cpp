#include "rpg/ai/pathfinding.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace obskur::rpg {

namespace {

constexpr std::uint32_t kNone = 0xFFFFFFFFu;
constexpr float kSqrt2 = 1.41421356f;

// The direction index (into kNavDirs) of a one-cell step, or -1.
int dirIndex(glm::ivec2 step) {
    for (int d = 0; d < 8; ++d) {
        if (kNavDirs[d] == step) return d;
    }
    return -1;
}

// Whether b follows a by a grid move (rather than an authored link).
bool gridHop(const NavGrid& grid, const NavCell& a, const NavCell& b) {
    const int d = dirIndex(b.cell - a.cell);
    return d >= 0 && grid.moveFloor(a, d) == b.floor;
}

template <class T, class Less>
void heapPush(std::vector<T>& heap, T v, Less less) {
    heap.push_back(v);
    std::push_heap(heap.begin(), heap.end(), less);
}

template <class T, class Less>
T heapPop(std::vector<T>& heap, Less less) {
    std::pop_heap(heap.begin(), heap.end(), less);
    T v = heap.back();
    heap.pop_back();
    return v;
}

// Orders a max-heap so the smallest cost comes first; ties go to the lower node, so searches are
// deterministic.
template <class T>
bool later(const T& a, const T& b) {
    return a.f > b.f || (a.f == b.f && a.node > b.node);
}

} // namespace

// --- PathSearch -----------------------------------------------------------------------------

void PathSearch::start(const NavGrid& grid, NavCell from, NavCell to) {
    grid_ = &grid;
    const std::size_t n = grid.nodeCount();
    if (g_.size() != n) {
        g_.assign(n, 0.0f);
        parent_.assign(n, kNone);
        seen_.assign(n, 0);
        closed_.assign(n, 0);
        stamp_ = 0;
    }
    if (++stamp_ == 0) { // wrapped: clear the stamps
        std::fill(seen_.begin(), seen_.end(), 0u);
        std::fill(closed_.begin(), closed_.end(), 0u);
        stamp_ = 1;
    }
    open_.clear();
    cost_ = 0.0f;
    if (!grid.walkable(from) || !grid.walkable(to)) {
        state_ = State::Failed;
        return;
    }
    from_ = static_cast<std::uint32_t>(grid.indexOf(from));
    goal_ = static_cast<std::uint32_t>(grid.indexOf(to));
    g_[from_] = 0.0f;
    parent_[from_] = kNone;
    seen_[from_] = stamp_;
    heapPush(open_, Open{heuristic(from_), from_}, later<Open>);
    state_ = State::Running;
}

float PathSearch::heuristic(std::uint32_t node) const {
    const NavCell a = grid_->cellAt(node);
    const NavCell b = grid_->cellAt(goal_);
    const glm::ivec2 d = glm::abs(a.cell - b.cell);
    const float lo = static_cast<float>(std::min(d.x, d.y));
    const float hi = static_cast<float>(std::max(d.x, d.y));
    return (hi - lo + kSqrt2 * lo) * static_cast<float>(grid_->tileSize());
}

PathSearch::State PathSearch::run(int maxExpansions, int& used) {
    if (state_ != State::Running) return state_;
    int expanded = 0;
    while (!open_.empty()) {
        if (maxExpansions > 0 && expanded >= maxExpansions) {
            used += expanded;
            return state_;
        }
        const Open top = heapPop(open_, later<Open>);
        if (closed_[top.node] == stamp_) continue;
        closed_[top.node] = stamp_;
        ++expanded;
        if (top.node == goal_) {
            cost_ = g_[goal_];
            state_ = State::Found;
            used += expanded;
            return state_;
        }
        const float g = g_[top.node];
        grid_->forEachNeighbour(grid_->cellAt(top.node), [&](NavCell to, float cost) {
            const auto i = static_cast<std::uint32_t>(grid_->indexOf(to));
            if (closed_[i] == stamp_) return;
            const float ng = g + cost;
            if (seen_[i] == stamp_ && g_[i] <= ng) return;
            seen_[i] = stamp_;
            g_[i] = ng;
            parent_[i] = top.node;
            heapPush(open_, Open{ng + heuristic(i), i}, later<Open>);
        });
    }
    used += expanded;
    state_ = State::Failed;
    return state_;
}

std::vector<NavCell> PathSearch::cells() const {
    std::vector<NavCell> out;
    if (state_ != State::Found) return out;
    for (std::uint32_t i = goal_; i != kNone; i = parent_[i]) out.push_back(grid_->cellAt(i));
    std::reverse(out.begin(), out.end());
    return out;
}

std::optional<NavPath> findPath(const NavGrid& grid, NavCell from, NavCell to) {
    PathSearch s;
    s.start(grid, from, to);
    int used = 0;
    if (s.run(0, used) != PathSearch::State::Found) return std::nullopt;
    NavPath p;
    p.cells = s.cells();
    p.points = smoothPath(grid, p.cells);
    p.cost = s.cost();
    return p;
}

// --- String-pulling -------------------------------------------------------------------------

bool walkableLine(const NavGrid& grid, NavCell a, NavCell b) {
    if (!grid.walkable(a) || !grid.walkable(b)) return false;
    const glm::ivec2 delta = b.cell - a.cell;
    const glm::ivec2 step{delta.x > 0 ? 1 : (delta.x < 0 ? -1 : 0),
                          delta.y > 0 ? 1 : (delta.y < 0 ? -1 : 0)};
    // Walk from centre to centre in cell units (Amanatides–Woo); a line through a corner takes
    // the diagonal move, which needs both detours.
    const float inf = std::numeric_limits<float>::infinity();
    const float dx = std::fabs(static_cast<float>(delta.x));
    const float dy = std::fabs(static_cast<float>(delta.y));
    float tMaxX = dx > 0.0f ? 0.5f / dx : inf;
    float tMaxY = dy > 0.0f ? 0.5f / dy : inf;
    const float tDeltaX = dx > 0.0f ? 1.0f / dx : inf;
    const float tDeltaY = dy > 0.0f ? 1.0f / dy : inf;
    NavCell cur = a;
    const int limit = std::abs(delta.x) + std::abs(delta.y) + 1;
    for (int i = 0; i < limit && cur.cell != b.cell; ++i) {
        glm::ivec2 s{0, 0};
        if (std::fabs(tMaxX - tMaxY) < 1.0e-5f) {
            s = step;
            tMaxX += tDeltaX;
            tMaxY += tDeltaY;
        } else if (tMaxX < tMaxY) {
            s.x = step.x;
            tMaxX += tDeltaX;
        } else {
            s.y = step.y;
            tMaxY += tDeltaY;
        }
        const int d = dirIndex(s);
        const int f = d >= 0 ? grid.moveFloor(cur, d) : -1;
        if (f < 0) return false;
        cur = NavCell{cur.cell + s, f};
    }
    return cur == b;
}

std::vector<glm::vec3> smoothPath(const NavGrid& grid, const std::vector<NavCell>& cells) {
    std::vector<glm::vec3> out;
    if (cells.empty()) return out;
    out.push_back(grid.point(cells.front()));
    const std::size_t n = cells.size();
    std::size_t i = 0;
    while (i + 1 < n) {
        if (!gridHop(grid, cells[i], cells[i + 1])) { // an authored link: keep both ends
            out.push_back(grid.point(cells[i + 1]));
            ++i;
            continue;
        }
        std::size_t k = i + 1;
        while (k + 1 < n && gridHop(grid, cells[k], cells[k + 1]) &&
               walkableLine(grid, cells[i], cells[k + 1])) {
            ++k;
        }
        out.push_back(grid.point(cells[k]));
        i = k;
    }
    return out;
}

// --- PathService ----------------------------------------------------------------------------

PathService::PathService(const NavGrid& grid, int expansionsPerStep, std::size_t cacheSize)
    : grid_(&grid), budget_(expansionsPerStep), cacheSize_(cacheSize) {}

PathRequestId PathService::request(glm::vec3 from, glm::vec3 to) {
    const auto a = grid_->locate(from);
    const auto b = grid_->locate(to);
    if (!a || !b) {
        const PathRequestId id = next_++;
        requests_[id] = Entry{.from = {}, .to = {}, .status = PathStatus::Failed, .path = {}};
        return id;
    }
    return request(*a, *b);
}

PathRequestId PathService::request(NavCell from, NavCell to) {
    const PathRequestId id = next_++;
    Entry e;
    e.from = from;
    e.to = to;
    if (!grid_->walkable(from) || !grid_->walkable(to)) {
        e.status = PathStatus::Failed;
    } else if (from == to) {
        auto p = std::make_shared<NavPath>();
        p->cells = {from};
        p->points = {grid_->point(from)};
        e.path = std::move(p);
        e.status = PathStatus::Found;
    } else if (const auto it = cache_.find({grid_->indexOf(from), grid_->indexOf(to)});
               it != cache_.end()) {
        it->second.used = ++clock_;
        e.path = it->second.path;
        e.status = PathStatus::Found;
        ++cacheHits_;
    } else {
        queue_.push_back(id);
    }
    requests_[id] = std::move(e);
    return id;
}

PathStatus PathService::status(PathRequestId id) const {
    const auto it = requests_.find(id);
    return it == requests_.end() ? PathStatus::Unknown : it->second.status;
}

std::shared_ptr<const NavPath> PathService::path(PathRequestId id) const {
    const auto it = requests_.find(id);
    return it == requests_.end() ? nullptr : it->second.path;
}

void PathService::release(PathRequestId id) {
    requests_.erase(id);
    if (active_ == id) active_ = 0;
}

void PathService::finish(Entry& e, PathSearch::State state) {
    if (state != PathSearch::State::Found) {
        e.status = PathStatus::Failed;
        return;
    }
    auto p = std::make_shared<NavPath>();
    p->cells = search_.cells();
    p->points = smoothPath(*grid_, p->cells);
    p->cost = search_.cost();
    e.path = p;
    e.status = PathStatus::Found;
    if (cacheSize_ == 0) return;
    if (cache_.size() >= cacheSize_) {
        auto oldest = cache_.begin();
        for (auto it = cache_.begin(); it != cache_.end(); ++it) {
            if (it->second.used < oldest->second.used) oldest = it;
        }
        cache_.erase(oldest);
    }
    cache_[{grid_->indexOf(e.from), grid_->indexOf(e.to)}] = Cached{p, ++clock_};
}

void PathService::step() {
    int used = 0;
    while (!queue_.empty() && (budget_ <= 0 || used < budget_)) {
        const PathRequestId id = queue_.front();
        const auto it = requests_.find(id);
        if (it == requests_.end()) { // released
            queue_.pop_front();
            continue;
        }
        Entry& e = it->second;
        // An identical search finished earlier in this queue answers from the cache.
        if (active_ != id) {
            const auto hit = cache_.find({grid_->indexOf(e.from), grid_->indexOf(e.to)});
            if (hit != cache_.end()) {
                hit->second.used = ++clock_;
                e.path = hit->second.path;
                e.status = PathStatus::Found;
                ++cacheHits_;
                queue_.pop_front();
                continue;
            }
            search_.start(*grid_, e.from, e.to);
            active_ = id;
        }
        const int left = budget_ > 0 ? budget_ - used : 0;
        const PathSearch::State s = search_.run(left, used);
        if (s == PathSearch::State::Running) break;
        finish(e, s);
        queue_.pop_front();
        active_ = 0;
    }
    lastExpansions_ = used;
}

void PathService::invalidate() {
    cache_.clear();
    active_ = 0;
}

// --- FlowField ------------------------------------------------------------------------------

FlowField FlowField::build(const NavGrid& grid, NavCell target, float maxCost) {
    FlowField ff;
    ff.grid_ = &grid;
    ff.target_ = target;
    const std::size_t n = grid.nodeCount();
    const float inf = std::numeric_limits<float>::infinity();
    ff.cost_.assign(n, inf);
    ff.next_.assign(n, kNone);
    if (!grid.walkable(target)) return ff;

    // Links into each node.
    std::unordered_map<std::size_t, std::vector<std::pair<NavCell, float>>> incoming;
    for (const NavLink& l : grid.links()) {
        if (!grid.walkable(l.from) || !grid.walkable(l.to)) continue;
        const float c = grid.linkCost(l);
        incoming[grid.indexOf(l.to)].push_back({l.from, c});
        if (l.twoWay) incoming[grid.indexOf(l.from)].push_back({l.to, c});
    }

    struct Item {
        float f;
        std::uint32_t node;
    };
    std::vector<Item> heap;
    const auto t = static_cast<std::uint32_t>(grid.indexOf(target));
    ff.cost_[t] = 0.0f;
    heapPush(heap, Item{0.0f, t}, later<Item>);
    while (!heap.empty()) {
        const Item top = heapPop(heap, later<Item>);
        if (top.f > ff.cost_[top.node]) continue;
        const NavCell at = grid.cellAt(top.node);
        const auto relax = [&](const NavCell& from, float c) {
            const auto i = static_cast<std::uint32_t>(grid.indexOf(from));
            const float nc = top.f + c;
            if (nc > maxCost || nc >= ff.cost_[i]) return;
            ff.cost_[i] = nc;
            ff.next_[i] = top.node;
            heapPush(heap, Item{nc, i}, later<Item>);
        };
        for (int d = 0; d < 8; ++d) {
            const glm::ivec2 cell = at.cell - kNavDirs[d];
            for (int f = 0; f < grid.floorCount(); ++f) {
                const NavCell from{cell, f};
                if (grid.contains(from) && grid.moveFloor(from, d) == at.floor) {
                    relax(from, grid.moveCost(from, at));
                }
            }
        }
        if (const auto it = incoming.find(top.node); it != incoming.end()) {
            for (const auto& [from, c] : it->second) relax(from, c);
        }
    }
    return ff;
}

std::optional<float> FlowField::cost(NavCell n) const {
    if (grid_ == nullptr || !grid_->contains(n)) return std::nullopt;
    const float c = cost_[grid_->indexOf(n)];
    if (std::isinf(c)) return std::nullopt;
    return c;
}

std::optional<NavCell> FlowField::next(NavCell n) const {
    if (grid_ == nullptr || !grid_->contains(n)) return std::nullopt;
    const std::uint32_t i = next_[grid_->indexOf(n)];
    if (i == kNone) return std::nullopt;
    return grid_->cellAt(i);
}

glm::vec2 FlowField::direction(glm::vec3 pos) const {
    if (grid_ == nullptr) return {0.0f, 0.0f};
    const auto at = grid_->locate(pos);
    if (!at) return {0.0f, 0.0f};
    const auto nx = next(*at);
    if (!nx) return {0.0f, 0.0f};
    const glm::vec2 d = glm::vec2(grid_->point(*nx)) - glm::vec2(pos);
    const float len = glm::length(d);
    return len > 1.0e-4f ? d / len : glm::vec2{0.0f, 0.0f};
}

} // namespace obskur::rpg
