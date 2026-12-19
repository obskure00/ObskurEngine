#pragma once

// The player-control system (ARCHITECTURE.md §7.6, §20; roadmap M3.8): turns the "move" axis,
// which is in screen space, into a world velocity for the entity's Body, and "jump" into a
// take-off. The full player controller (buffering, coyote time, abilities) is rpg/actors (§13).

#include "sim/scene/reflect.hpp"
#include "sim/scene/scheduler.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <string>

namespace obskur::scene {

// The direction a sprite faces, as the devart character rows: south, west, east, north.
enum class Facing : std::uint8_t { South, West, East, North };

struct PlayerControl {
    float speed = 90.0f;      // world units per second along the ground
    float jumpSpeed = 160.0f; // take-off speed; 160 clears a 16-unit ledge (§8.3)
    Facing facing = Facing::South; // last direction of motion, written by the system
    bool moving = false;           // whether the move axis was held this step
    // Optionally turn a tagged Animator with the move axis without changing its clip.
    bool turnAnimator = false;
    // Optional looping locomotion clip whose first frame doubles as the standing pose.
    std::string strideClip;
};
OBSKUR_COMPONENT(PlayerControl, speed, jumpSpeed, facing, moving, turnAnimator, strideClip)

// The world direction (unit length, or zero) that a screen-space direction points along. Screen
// right is world (1, −1)/√2 and screen down is (1, 1)/√2 (§4.1), so the pad's diagonals walk
// along the map's axes and its cardinal directions along the diagonals.
glm::vec2 screenToWorldDirection(glm::vec2 screen);
// The inverse: the screen direction (unit length, or zero) a world direction on flat ground
// projects to, which is where a stick must point to walk that way (autopilots, AI-driven input).
glm::vec2 worldToScreenDirection(glm::vec2 world);

// The facing for a screen-space direction: whichever of the four screen directions it is
// closest to (south wins ties with east or west, as a walk cycle reads best that way).
Facing facingFrom(glm::vec2 screen);

// The system: for every entity with PlayerControl and physics::Body, sets Body::velocity from
// the move axis (speed scales with the stick's length) and Body::vz to jumpSpeed when jump is
// pressed on the ground. Add it to Phase::Gameplay.
void playerControl(SystemContext& ctx);

} // namespace obskur::scene
