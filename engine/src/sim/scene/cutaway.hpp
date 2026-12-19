#pragma once
#include <glm/vec2.hpp>
#include <vector>

namespace obskur::scene {
// South/east faces with a common +X,+Y corner reveal as one building.
struct RevealCorner {};

// A render-only map binding. A hidden member keeps its collision, authored
// visibility and gameplay components. Multiple rooms may share a member.
struct Cutaway {
    struct Room {
        glm::vec2 lo, hi;
        int floor;
    };
    std::vector<Room> rooms;
    bool hides(glm::vec2 xy, int floor) const {
        for (const auto& r : rooms) {
            if (floor == r.floor && xy.x >= r.lo.x && xy.y >= r.lo.y && xy.x < r.hi.x &&
                xy.y < r.hi.y)
                return true;
        }
        return false;
    }
};
} // namespace obskur::scene
