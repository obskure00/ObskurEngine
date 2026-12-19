#include "sim/scene/player_control.hpp"

#include "sim/anim/animator.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <cmath>

namespace obskur::scene {

glm::vec2 screenToWorldDirection(glm::vec2 screen) {
    // Projected (sx, sy) = (x − y, (x + y)/2) on flat ground, so x = sy + sx/2, y = sy − sx/2:
    // a direction of equal length on screen.
    const glm::vec2 w{screen.y + screen.x * 0.5f, screen.y - screen.x * 0.5f};
    const float len = std::sqrt(w.x * w.x + w.y * w.y);
    if (len == 0.0f) return {0.0f, 0.0f};
    return w / len;
}

glm::vec2 worldToScreenDirection(glm::vec2 world) {
    const glm::vec2 s{world.x - world.y, (world.x + world.y) * 0.5f};
    const float len = std::sqrt(s.x * s.x + s.y * s.y);
    if (len == 0.0f) return {0.0f, 0.0f};
    return s / len;
}

Facing facingFrom(glm::vec2 screen) {
    if (std::abs(screen.x) > std::abs(screen.y)) {
        return screen.x > 0.0f ? Facing::East : Facing::West;
    }
    return screen.y < 0.0f ? Facing::North : Facing::South;
}

namespace {
anim::Direction poseDirection(glm::vec2 move) {
    // Nearest 45-degree sector, in screen coordinates. No trig at runtime.
    constexpr float boundary = 0.41421356f; // tan(pi / 8)
    using D = anim::Direction;
    if (std::abs(move.y) <= boundary * std::abs(move.x)) return move.x > 0 ? D::E : D::W;
    if (std::abs(move.x) <= boundary * std::abs(move.y)) return move.y > 0 ? D::S : D::N;
    if (move.y > 0) return move.x > 0 ? D::SE : D::SW;
    return move.x > 0 ? D::NE : D::NW;
}
} // namespace

void playerControl(SystemContext& ctx) {
    const glm::vec2 move = ctx.input.axis("move");
    const float amount = std::sqrt(move.x * move.x + move.y * move.y);
    const bool jump = ctx.input.pressed("jump");
    for (auto [e, control, body] : ctx.registry.view<PlayerControl, physics::Body>().each()) {
        if (const auto* seat = ctx.registry.try_get<anim::Saddle>(e);
            seat && (seat->transitioning || !seat->mounted)) {
            control.moving = false;
            body.velocity = {};
            continue;
        }
        control.moving = amount > 0.0f;
        body.velocity = screenToWorldDirection(move) * (control.speed * std::fmin(amount, 1.0f));
        if (control.moving) {
            control.facing = facingFrom(move);
            if (control.turnAnimator) {
                if (auto* animator = ctx.registry.try_get<anim::Animator>(e))
                    animator->direction = poseDirection(move);
            }
        }
        if (jump && body.onGround) body.vz = control.jumpSpeed;
    }
}

} // namespace obskur::scene
