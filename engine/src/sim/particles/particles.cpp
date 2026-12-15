#include "sim/particles/particles.hpp"

#include "core/det_math.hpp"
#include "sim/fx/weather.hpp"
#include "sim/fx/wind.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace obskur::scene {

namespace {

// Uniform in [−j, j].
float jitter(Rng& rng, float j) {
    return j > 0.0f ? rng.uniform(-j, j) : 0.0f;
}

void spawn(ParticlePool& pool, const ParticleEmitter& em, glm::vec3 centre) {
    Rng& r = pool.rng;
    const float x = centre.x + jitter(r, em.area.x);
    const float y = centre.y + jitter(r, em.area.y);
    const float z = centre.z + jitter(r, em.area.z);
    pool.x.push_back(x);
    pool.y.push_back(y);
    pool.z.push_back(z);
    pool.prevX.push_back(x);
    pool.prevY.push_back(y);
    pool.prevZ.push_back(z);
    pool.vx.push_back(em.velocity.x + jitter(r, em.velocityJitter.x));
    pool.vy.push_back(em.velocity.y + jitter(r, em.velocityJitter.y));
    pool.vz.push_back(em.velocity.z + jitter(r, em.velocityJitter.z));
    pool.age.push_back(0.0f);
    pool.life.push_back(std::max(em.lifetime + jitter(r, em.lifetimeJitter), 0.01f));
}

// The ground under a particle: the map's highest floor at or below it, z = 0 without a map,
// none over a hole or outside the map.
std::optional<float> groundUnder(const world::TileMap& map, float x, float y, float maxZ) {
    if (map.width() <= 0) return 0.0f <= maxZ ? std::optional<float>(0.0f) : std::nullopt;
    return world::groundZ(map, {x, y}, maxZ);
}

bool outside(float v, float centre, float half) {
    return half > 0.0f && std::abs(v - centre) > 1.5f * half;
}

} // namespace

void ParticlePool::remove(std::size_t i) {
    const auto pop = [i](std::vector<float>& v) {
        v[i] = v.back();
        v.pop_back();
    };
    pop(x), pop(y), pop(z), pop(prevX), pop(prevY), pop(prevZ);
    pop(vx), pop(vy), pop(vz), pop(age), pop(life);
}

void ParticlePool::clear() {
    for (auto* v : {&x, &y, &z, &prevX, &prevY, &prevZ, &vx, &vy, &vz, &age, &life}) v->clear();
}

glm::vec3 viewCentreAt(const Scene& scene, float z) {
    // Projected (sx, sy) = (x − y, (x + y)/2 − z), solved for x and y at height z.
    const glm::vec2 c = scene.viewCentre();
    const float sum = 2.0f * (c.y + z);
    return {(sum + c.x) * 0.5f, (sum - c.x) * 0.5f, z};
}

void stepPool(ParticlePool& pool, const ParticleEmitter& em, glm::vec3 centre,
              const Environment& env, const world::TileMap& map, float dt, double seconds) {
    // Move, age and bounce the live ones.
    const float keep = 1.0f / (1.0f + std::max(em.drag, 0.0f) * dt);
    const float pull = std::clamp(em.wind * dt, 0.0f, 1.0f);
    const float friction = 1.0f / (1.0f + 4.0f * dt);
    for (std::size_t i = 0; i < pool.size(); ++i) {
        pool.prevX[i] = pool.x[i];
        pool.prevY[i] = pool.y[i];
        pool.prevZ[i] = pool.z[i];
        if (pull > 0.0f) {
            const glm::vec2 w = fx::windAt(env, {pool.x[i], pool.y[i]}, seconds);
            pool.vx[i] += (w.x - pool.vx[i]) * pull;
            pool.vy[i] += (w.y - pool.vy[i]) * pull;
        }
        pool.vz[i] += em.gravity * dt;
        pool.vx[i] *= keep;
        pool.vy[i] *= keep;
        pool.vz[i] *= keep;
        float dx = pool.vx[i] * dt;
        float dy = pool.vy[i] * dt;
        if (em.flutter != 0.0f && pool.vz[i] != 0.0f) {
            // Side to side across the screen (x − y), on a phase and rate of its own from its
            // lifetime, so neighbours swing out of step.
            const float rate = 2.0f + std::fmod(pool.life[i] * 7.31f, 1.5f);
            const float s = det::sin(pool.age[i] * rate + pool.life[i] * 13.7f) * em.flutter * dt;
            dx += s * 0.5f;
            dy -= s * 0.5f;
        }
        pool.x[i] += dx;
        pool.y[i] += dy;
        pool.z[i] += pool.vz[i] * dt;
        pool.age[i] += dt;
        if (!em.collide || pool.vz[i] > 0.0f) continue;
        // The ground at or below where it was, so a particle under a ledge stays under it.
        const auto g = groundUnder(map, pool.x[i], pool.y[i], pool.prevZ[i] + 0.5f);
        if (!g || pool.z[i] >= *g) continue;
        pool.z[i] = *g;
        if (em.dieOnGround) {
            pool.life[i] = pool.age[i]; // it ends on the ground
            continue;
        }
        pool.vz[i] = -pool.vz[i] * std::clamp(em.bounce, 0.0f, 1.0f);
        if (pool.vz[i] < 2.0f) pool.vz[i] = 0.0f; // at rest: it slides to a stop
        pool.vx[i] *= friction;
        pool.vy[i] *= friction;
    }
    for (std::size_t i = pool.size(); i-- > 0;) {
        const bool gone = pool.age[i] >= pool.life[i] ||
                          (em.ambient && (outside(pool.x[i], centre.x, em.area.x) ||
                                          outside(pool.y[i], centre.y, em.area.y)));
        if (gone) pool.remove(i);
    }

    // Spawn the new ones.
    if (!em.enabled) {
        pool.pending = 0.0f;
        return;
    }
    int count = 0;
    if (!pool.started) count += std::max(em.burst, 0);
    pool.started = true;
    pool.pending += std::max(em.rate, 0.0f) * dt;
    const float whole = std::floor(pool.pending);
    pool.pending -= whole;
    count += static_cast<int>(whole);
    const auto room =
        static_cast<int>(std::max(em.maxParticles, 0)) - static_cast<int>(pool.size());
    count = std::min(count, room);
    for (int i = 0; i < count; ++i) spawn(pool, em, centre);
}

void stepParticles(Scene& scene, float dt, double seconds) {
    entt::registry& reg = scene.registry();
    // Pools whose emitter was removed go with it.
    std::vector<entt::entity> orphans;
    for (const auto e : reg.view<ParticlePool>(entt::exclude<ParticleEmitter>))
        orphans.push_back(e);
    for (const auto e : orphans) reg.remove<ParticlePool>(e);

    const Environment& env = scene.zonedEnvironment();
    const world::TileMap& map = scene.map();
    for (const auto [e, t, em] : reg.view<const Transform, const ParticleEmitter>().each()) {
        auto& pool = reg.get_or_emplace<ParticlePool>(e);
        if (!pool.started) {
            const std::uint64_t s = splitMix64(static_cast<std::uint64_t>(entt::to_integral(e)) ^
                                               (std::uint64_t(em.seed) << 32));
            pool.rng = Rng(s, splitMix64(s));
        }
        const glm::vec3 centre = em.ambient ? viewCentreAt(scene, t.z + em.offset.z)
                                            : glm::vec3(t.x, t.y, t.z) + em.offset;
        stepPool(pool, em, centre, env, map, dt, seconds);
    }
    fx::stepWeather(scene, dt, seconds);
}

std::size_t particleCount(const Scene& scene) {
    std::size_t n = 0;
    for (const auto [e, pool] : scene.registry().view<const ParticlePool>().each())
        n += pool.size();
    for (const ParticlePool& pool : scene.weather().pools) n += pool.size();
    return n;
}

void registerParticleComponents() {
    registerEnum<ParticleMode>("ParticleMode", {{"Opaque", ParticleMode::Opaque},
                                                {"Translucent", ParticleMode::Translucent},
                                                {"Emissive", ParticleMode::Emissive}});
    registerComponent<ParticleEmitter>();
    markAssetField<ParticleEmitter>("image");
}

} // namespace obskur::scene
