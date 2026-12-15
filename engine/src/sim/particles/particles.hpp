#pragma once

// Particles (ARCHITECTURE.md §11, roadmap M8.1).
//
// A ParticleEmitter on an entity with a Transform spawns particles into a struct-of-arrays pool
// (ParticlePool, added by the scene's built-in "particles" system in the Fx phase) and moves
// them every fixed step: gravity along z, drag, a pull toward the wind field (fx/wind.hpp) and,
// with `collide`, a bounce off the ground under them (the map's floors, or z = 0 without a map).
//
// Spawning: `rate` particles per second plus `burst` once when the emitter starts, at most
// `maxParticles` alive. Each starts at the foot point + `offset`, spread uniformly over ±`area`
// (world units), with `velocity` ± `velocityJitter` and a lifetime of `lifetime` ± `lifetimeJitter`
// seconds. With `ambient`, the spawn box follows the camera instead: it is centred on the world
// point under the view's centre at the emitter's height (fireflies, pollen, dust motes), and a
// particle that drifts out of a box 1.5 times as large ends early.
//
// Looks: with image 0xFFFFFFFF (kParticlePixel) a particle is a block of `pixelSize` pixels
// (1 × 1: one pixel; 1 × 4: a rain streak above the particle's point); otherwise it draws the
// image (as Sprite::image), or a `frameSize` frame of it, stepping through `frames` frames laid
// left to right over its life. The colour goes from `color` to `colorEnd` over its life as a
// multiplicative tint. `mode` picks how it draws: Opaque (in the G-buffer, lit, binary alpha),
// Translucent (blended after lighting, far to near; the tint's alpha fades it) or Emissive
// (unlit: the tinted texels are its light, and it blooms at `emissiveStrength`).
//
// `flutter` (world units per second) swings a particle from side to side as it falls, each on its
// own phase (leaves, snow), and with `dieOnGround` it ends where it reaches the ground (rain).
//
// Particles are visual: they draw from their own random stream (seeded from the emitter's
// entity and `seed`), so spawning one more never shifts the scene's Rng, and they are left out
// of the state hash. They are still stepped deterministically with the fixed step.

#include "sim/scene/reflect.hpp"

#include "core/rng.hpp"

#include <glm/ext/vector_int2.hpp>
#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::world {
class TileMap;
}

namespace obskur::scene {

class Scene;
struct Environment;

inline constexpr std::uint32_t kParticlePixel = 0xFFFFFFFFu;

enum class ParticleMode : std::uint8_t { Opaque, Translucent, Emissive };

struct ParticleEmitter {
    bool enabled = true;
    float rate = 10.0f;
    int burst = 0;
    int maxParticles = 256;
    float lifetime = 2.0f;
    float lifetimeJitter = 0.5f;
    glm::vec3 offset{0.0f, 0.0f, 0.0f};
    glm::vec3 area{0.0f, 0.0f, 0.0f};
    glm::vec3 velocity{0.0f, 0.0f, 20.0f};
    glm::vec3 velocityJitter{5.0f, 5.0f, 5.0f};
    float gravity = -60.0f; // world units per second², along z
    float drag = 0.0f; // per second: v ← v / (1 + drag·dt)
    float wind = 0.0f; // 0–1 per second: how fast xy velocity turns into the wind
    bool collide = true;
    float bounce = 0.3f; // vertical speed kept on a bounce
    bool ambient = false;
    std::uint32_t image = kParticlePixel;
    glm::ivec2 frameSize{0, 0};
    int frames = 1;
    glm::ivec2 pixelSize{1, 1};
    float flutter = 0.0f;
    bool dieOnGround = false;
    glm::u8vec4 color{255, 255, 255, 255};
    glm::u8vec4 colorEnd{255, 255, 255, 255};
    ParticleMode mode = ParticleMode::Opaque;
    float emissiveStrength = 1.0f;
    std::uint32_t seed = 0;
};
OBSKUR_COMPONENT(ParticleEmitter, enabled, rate, burst, maxParticles, lifetime, lifetimeJitter,
                 offset, area, velocity, velocityJitter, gravity, drag, wind, collide, bounce,
                 ambient, image, frameSize, frames, pixelSize, flutter, dieOnGround, color,
                 colorEnd, mode, emissiveStrength, seed)

// The live particles of one emitter, struct of arrays (§11). Index i of every array is one
// particle; removal swaps the last one in. prev* hold the positions at the start of the step,
// for interpolation (§9.2). Not reflected and not saved: particles are visual state.
struct ParticlePool {
    std::vector<float> x, y, z;
    std::vector<float> prevX, prevY, prevZ;
    std::vector<float> vx, vy, vz;
    std::vector<float> age, life;
    Rng rng;
    float pending = 0.0f; // fractional particles owed by `rate`
    bool started = false; // the burst has been spawned

    std::size_t size() const { return x.size(); }
    void remove(std::size_t i);
    void clear();
};

// The world point under the centre of the view at height z: where ambient emitters spawn.
glm::vec3 viewCentreAt(const Scene& scene, float z);

// Moves, ages, bounces and ends one pool's particles by dt, then spawns its new ones around
// `centre` (world). The pool's rng must already be seeded. Emitters and the weather share it.
void stepPool(ParticlePool& pool, const ParticleEmitter& em, glm::vec3 centre,
              const Environment& env, const world::TileMap& map, float dt, double seconds);

// Steps every emitter's particles by dt; seconds is the simulation time, for the gusts of the
// wind field (fx/wind.hpp). The scene's "particles" system calls it in the Fx phase.
void stepParticles(Scene& scene, float dt, double seconds);

// Live particles in the scene, the weather's included.
std::size_t particleCount(const Scene& scene);

// Registers ParticleEmitter and ParticleMode with entt::meta (Scene's constructor calls it).
void registerParticleComponents();

} // namespace obskur::scene
