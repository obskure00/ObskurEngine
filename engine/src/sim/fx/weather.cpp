#include "sim/fx/weather.hpp"

#include "core/rng.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>

namespace obskur::fx {

namespace {

// Half the spawn box in x and y: enough for a 320 × 180 view (the projected box is 4 × as wide
// as tall, see weather.hpp), so integer-expand windows stay covered.
constexpr float kReach = 160.0f;

glm::u8vec4 opaque(glm::u8vec3 c) {
    return {c.r, c.g, c.b, 255};
}

} // namespace

scene::ParticleEmitter weatherEmitter(const scene::Environment& env, WeatherKind kind) {
    scene::ParticleEmitter em;
    em.ambient = true;
    em.collide = true;
    em.bounce = 0.0f;
    em.velocityJitter = {0.0f, 0.0f, 0.0f};
    em.area = {kReach, kReach, 0.0f};
    em.image = scene::kParticlePixel;
    float intensity = 0.0f;
    switch (kind) {
    case WeatherKind::Rain:
        intensity = env.rain;
        em.rate = 640.0f;
        em.maxParticles = 1024;
        em.lifetime = 3.0f;
        em.lifetimeJitter = 0.0f;
        em.velocity = {env.windX, env.windY, -220.0f}; // it starts with the wind
        em.velocityJitter = {0.0f, 0.0f, 20.0f};
        em.gravity = 0.0f;
        em.wind = 1.0f;
        em.dieOnGround = true;
        em.pixelSize = {1, 4};
        em.color = em.colorEnd = {env.rainColor.r, env.rainColor.g, env.rainColor.b, 150};
        em.mode = scene::ParticleMode::Translucent;
        break;
    case WeatherKind::Snow:
        intensity = env.snow;
        em.rate = 160.0f;
        em.maxParticles = 1024;
        em.lifetime = 8.0f;
        em.lifetimeJitter = 1.0f;
        em.velocity = {0.0f, 0.0f, -18.0f};
        em.velocityJitter = {2.0f, 2.0f, 4.0f};
        em.gravity = 0.0f;
        em.wind = 0.5f;
        em.flutter = 6.0f;
        em.color = em.colorEnd = opaque(env.snowColor);
        break;
    case WeatherKind::Leaves:
        intensity = env.leaves;
        em.rate = 24.0f;
        em.maxParticles = 256;
        em.lifetime = 11.0f;
        em.lifetimeJitter = 1.5f;
        em.velocity = {0.0f, 0.0f, -12.0f};
        em.velocityJitter = {3.0f, 3.0f, 3.0f};
        em.gravity = 0.0f;
        em.wind = 0.8f;
        em.flutter = 16.0f;
        em.pixelSize = {2, 1};
        em.color = opaque(env.leafColor);
        em.colorEnd = {static_cast<std::uint8_t>(env.leafColor.r * 3 / 4),
                       static_cast<std::uint8_t>(env.leafColor.g * 3 / 4),
                       static_cast<std::uint8_t>(env.leafColor.b * 3 / 4), 255};
        break;
    }
    intensity = std::clamp(intensity, 0.0f, 1.0f);
    em.enabled = intensity > 0.0f;
    em.rate *= intensity;
    return em;
}

glm::vec3 weatherCentre(const scene::Scene& scene) {
    const float h = std::max(scene.zonedEnvironment().weatherHeight, 0.0f);
    const glm::vec3 ground = scene::viewCentreAt(scene, 0.0f);
    return {ground.x + h * 0.5f, ground.y + h * 0.5f, h};
}

void stepWeather(scene::Scene& scene, float dt, double seconds) {
    const scene::Environment& env = scene.zonedEnvironment();
    WeatherPools& weather = scene.weather();
    const glm::vec3 centre = weatherCentre(scene);
    for (std::size_t k = 0; k < kWeatherKinds; ++k) {
        scene::ParticlePool& pool = weather.pools[k];
        const scene::ParticleEmitter em = weatherEmitter(env, static_cast<WeatherKind>(k));
        if (!em.enabled && pool.size() == 0) {
            pool.pending = 0.0f;
            continue;
        }
        if (!pool.started) {
            const std::uint64_t s = splitMix64(0x7765617468657200ull + k);
            pool.rng = Rng(s, splitMix64(s));
        }
        stepPool(pool, em, centre, env, scene.map(), dt, seconds);
    }
}

} // namespace obskur::fx
