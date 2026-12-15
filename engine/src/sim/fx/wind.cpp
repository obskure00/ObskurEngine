#include "sim/fx/wind.hpp"

#include "sim/fx/reveal.hpp"

#include "core/det_math.hpp"
#include "sim/scene/environment.hpp"

#include <cmath>

namespace obskur::fx {

float gustAt(const scene::Environment& env, glm::vec2 xy, double seconds) {
    if (env.windGust == 0.0f) return 1.0f;
    // Distance along the wind's direction (x + y without wind), so the waves roll downwind.
    const float speed = det::sqrt(env.windX * env.windX + env.windY * env.windY);
    const float along =
        speed > 1e-4f ? (xy.x * env.windX + xy.y * env.windY) / speed : (xy.x + xy.y) * 0.70710678f;
    const double scale = env.windGustScale > 1.0f ? double(env.windGustScale) : 1.0;
    // The phase in turns, wrapped in double before the float sine so long runs keep precision.
    const double turns = seconds * double(env.windGustHz) - double(along) / scale;
    const auto phase = static_cast<float>(turns - std::floor(turns));
    return 1.0f + env.windGust * det::sin(phase * det::kTwoPi);
}

glm::vec2 windAt(const scene::Environment& env, glm::vec2 xy, double seconds) {
    return glm::vec2(env.windX, env.windY) * gustAt(env, xy, seconds);
}

void registerFxComponents() {
    scene::registerComponent<CoverBender>();
    scene::registerComponent<RevealFocus>();
}

float swayAt(const scene::Environment& env, glm::vec2 xy, double seconds) {
    const glm::vec2 w = windAt(env, xy, seconds);
    const float per = env.windSway > 0.01f ? env.windSway : 0.01f;
    return (w.x - w.y) / per;
}

} // namespace obskur::fx
