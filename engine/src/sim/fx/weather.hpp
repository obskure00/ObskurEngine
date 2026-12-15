#pragma once

// Weather (ARCHITECTURE.md §9.10, roadmap M8.4): rain, snow and falling leaves as particles
// that fill the view, set by the environment's rain, snow and leaves (0–1 each, any mix).
//
// Each kind is a built-in ambient emitter (weatherEmitter) whose pool lives in the scene rather
// than on an entity, so turning weather on never shifts entity ids or the state hash. Its spawn
// box hangs weatherHeight world units over the ground under the view's centre, moved half that
// toward the camera so the particles fill the screen from its top edge down to where they land:
//
// - Rain: 1 × 4 translucent streaks falling fast, carried by the wind, ending on the ground.
// - Snow: single opaque flakes that drift down, swing a little and settle for a moment.
// - Leaves: 2 × 1 opaque leaves that tumble from side to side in the wind and settle.
//
// The surface response (wetness darkening and specular) is in the lighting and composite
// passes, driven by Environment::wetness.

#include "sim/particles/particles.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace obskur::scene {
class Scene;
struct Environment;
} // namespace obskur::scene

namespace obskur::fx {

enum class WeatherKind : std::uint8_t { Rain, Snow, Leaves };
inline constexpr std::size_t kWeatherKinds = 3;

// The weather's particles, one pool per kind (not reflected, not saved, not hashed).
struct WeatherPools {
    std::array<scene::ParticlePool, kWeatherKinds> pools;
};

// The emitter a weather kind uses at the environment's settings (enabled when its intensity is
// above 0; the rate scales with it).
scene::ParticleEmitter weatherEmitter(const scene::Environment& env, WeatherKind kind);

// The centre of the weather's spawn box (see above).
glm::vec3 weatherCentre(const scene::Scene& scene);

// Steps the weather's pools; stepParticles calls it after the emitters.
void stepWeather(scene::Scene& scene, float dt, double seconds);

} // namespace obskur::fx
