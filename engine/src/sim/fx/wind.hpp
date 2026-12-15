#pragma once

// The wind field (ARCHITECTURE.md §11, roadmap M8.2). The environment's wind (windX, windY) is
// the mean; gusts swell and ease it by up to ±windGust of itself, windGustHz times a second, in
// waves windGustScale world units long that travel along the wind, so a row of trees sways in a
// ripple rather than in lockstep. Pure functions of the environment, the place and the time,
// computed with det:: maths, so the simulation (particles) and the renderer (sway) agree and
// replays match.

#include <glm/vec2.hpp>

namespace obskur::scene {
struct Environment;
}

namespace obskur::fx {

// The gust factor at xy: 1 ± windGust.
float gustAt(const scene::Environment& env, glm::vec2 xy, double seconds);

// The wind at xy, world units per second (x east, y south).
glm::vec2 windAt(const scene::Environment& env, glm::vec2 xy, double seconds);

// How far a swaying sprite standing at xy leans at its top, in pixels per unit of Sprite::sway
// (screen x, positive to the right): the wind across the screen (x − y) over windSway.
float swayAt(const scene::Environment& env, glm::vec2 xy, double seconds);

} // namespace obskur::fx
