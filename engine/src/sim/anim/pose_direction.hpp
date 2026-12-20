#pragma once

#include "sim/anim/sprite_sheet.hpp"

#include <glm/vec2.hpp>

#include <cmath>

namespace obskur::anim {

inline Direction poseDirection(glm::vec2 move) {
    // Nearest 45-degree sector, in screen coordinates. No trig at runtime.
    constexpr float boundary = 0.41421356f; // tan(pi / 8)
    using D = Direction;
    if (std::abs(move.y) <= boundary * std::abs(move.x)) return move.x > 0 ? D::E : D::W;
    if (std::abs(move.x) <= boundary * std::abs(move.y)) return move.y > 0 ? D::S : D::N;
    if (move.y > 0) return move.x > 0 ? D::SE : D::SW;
    return move.x > 0 ? D::NE : D::NW;
}

} // namespace obskur::anim
