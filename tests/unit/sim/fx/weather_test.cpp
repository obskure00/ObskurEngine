// Weather (roadmap M8.4, ARCHITECTURE.md §9.10): rain, snow and leaves fill the view from the
// scene's own pools, rain ends on the ground, snow and leaves settle, leaves flutter, the rate
// follows the intensity, and none of it reaches entities or the state hash.

#include "sim/fx/weather.hpp"
#include "sim/particles/particles.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <cmath>

using namespace obskur;
using fx::WeatherKind;
using scene::ParticlePool;

namespace {

constexpr float kDt = 1.0f / 60.0f;

void run(scene::Scene& s, int steps) {
    for (int i = 0; i < steps; ++i) s.step(kDt);
}

const ParticlePool& pool(const scene::Scene& s, WeatherKind k) {
    return s.weather().pools[static_cast<std::size_t>(k)];
}

} // namespace

TEST_CASE("weather: off by default, and each kind fills its own pool") {
    scene::Scene s;
    run(s, 30);
    for (const auto& p : s.weather().pools) CHECK(p.size() == 0u);
    CHECK(scene::particleCount(s) == 0u);

    s.environment().rain = 1.0f;
    run(s, 60);
    CHECK(pool(s, WeatherKind::Rain).size() > 200u);
    CHECK(pool(s, WeatherKind::Snow).size() == 0u);
    CHECK(pool(s, WeatherKind::Leaves).size() == 0u);
    CHECK(scene::particleCount(s) == pool(s, WeatherKind::Rain).size());
    // No entities were made for it.
    CHECK(s.registry().view<ParticlePool>().size() == 0u);

    // Turned off, the drops in the air still fall and end; no new ones start.
    s.environment().rain = 0.0f;
    run(s, 120);
    CHECK(pool(s, WeatherKind::Rain).size() == 0u);
}

TEST_CASE("weather: the spawn box hangs over the view, moved toward the camera") {
    scene::Scene s;
    s.environment().weatherHeight = 80.0f;
    s.setViewCentre({30.0f, 12.0f});
    const glm::vec3 c = fx::weatherCentre(s);
    CHECK(c.z == 80.0f);
    // Across the screen it is the view centre; down the screen half the height above it, so
    // the falling particles end half the height below it.
    CHECK(c.x - c.y == doctest::Approx(30.0f));
    CHECK((c.x + c.y) * 0.5f - c.z == doctest::Approx(12.0f - 40.0f));
}

TEST_CASE("weather: rain falls fast with the wind and ends on the ground") {
    scene::Scene s;
    scene::Environment& env = s.environment();
    env.rain = 1.0f;
    env.windGust = 0.0f;
    env.windX = 12.0f;
    env.windY = 0.0f;
    run(s, 90);
    const ParticlePool& p = pool(s, WeatherKind::Rain);
    REQUIRE(p.size() > 100u);
    int carried = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        CHECK(p.z[i] > 0.0f); // none lies on the ground
        CHECK(p.vz[i] < -150.0f);
        carried += std::abs(p.vx[i] - 12.0f) < 0.5f ? 1 : 0;
    }
    CHECK(carried > int(p.size()) * 9 / 10);
    const scene::ParticleEmitter em = fx::weatherEmitter(env, WeatherKind::Rain);
    CHECK(em.mode == scene::ParticleMode::Translucent);
    CHECK(em.pixelSize == glm::ivec2(1, 4));
}

TEST_CASE("weather: snow and leaves settle on the ground and stay a while") {
    scene::Scene s;
    s.environment().snow = 1.0f;
    s.environment().leaves = 1.0f;
    run(s, 60 * 8);
    for (const WeatherKind k : {WeatherKind::Snow, WeatherKind::Leaves}) {
        const ParticlePool& p = pool(s, k);
        REQUIRE(p.size() > 20u);
        int resting = 0;
        int falling = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            CHECK(p.z[i] >= 0.0f);
            resting += p.z[i] == 0.0f && p.vz[i] == 0.0f ? 1 : 0;
            falling += p.z[i] > 0.0f ? 1 : 0;
        }
        CHECK(resting > 0);
        CHECK(falling > 0);
    }
}

TEST_CASE("weather: the rate follows the intensity") {
    const auto count = [](float rain) {
        scene::Scene s;
        s.environment().rain = rain;
        run(s, 20); // shorter than the fall, so none has landed yet
        return pool(s, WeatherKind::Rain).size();
    };
    const std::size_t full = count(1.0f);
    const std::size_t half = count(0.5f);
    CHECK(full > 150u);
    CHECK(std::abs(double(half) - double(full) * 0.5) <= 2.0);
    CHECK(count(0.0f) == 0u);
    CHECK(fx::weatherEmitter(scene::Environment{}, WeatherKind::Snow).enabled == false);
}

TEST_CASE("weather: deterministic and out of the state hash") {
    scene::Scene a({.seed = 3}), b({.seed = 3}), dry({.seed = 3});
    a.environment().snow = b.environment().snow = 0.7f;
    run(a, 120);
    run(b, 120);
    run(dry, 120);
    const ParticlePool& pa = pool(a, WeatherKind::Snow);
    const ParticlePool& pb = pool(b, WeatherKind::Snow);
    REQUIRE(pa.size() > 50u);
    CHECK(pa.x == pb.x);
    CHECK(pa.z == pb.z);
    // The weather setting is state, the flakes are not.
    dry.environment().snow = 0.7f;
    CHECK(scene::stateHash(a) == scene::stateHash(dry));
}

TEST_CASE("particles: flutter swings across the screen, not along the view") {
    scene::Scene s;
    scene::ParticleEmitter em;
    em.rate = 0.0f;
    em.burst = 1;
    em.lifetime = 100.0f;
    em.lifetimeJitter = 0.0f;
    em.velocity = {0.0f, 0.0f, -1.0f};
    em.velocityJitter = {0.0f, 0.0f, 0.0f};
    em.gravity = 0.0f;
    em.collide = false;
    em.flutter = 20.0f;
    const auto e = s.spawn({10.0f, 10.0f, 50.0f});
    s.registry().emplace<scene::ParticleEmitter>(e, em);
    float lo = 1e9f;
    float hi = -1e9f;
    for (int i = 0; i < 180; ++i) {
        s.step(kDt);
        const auto& p = s.registry().get<ParticlePool>(e);
        REQUIRE(p.size() == 1u);
        CHECK(p.x[0] + p.y[0] == doctest::Approx(20.0f)); // only x − y moves
        lo = std::min(lo, p.x[0] - p.y[0]);
        hi = std::max(hi, p.x[0] - p.y[0]);
    }
    CHECK(hi - lo > 4.0f); // 20 / (2 to 3.5 per second) either side of its middle
}

TEST_CASE("particles: die on the ground") {
    scene::Scene s;
    scene::ParticleEmitter em;
    em.rate = 0.0f;
    em.burst = 5;
    em.lifetime = 100.0f;
    em.velocity = {0.0f, 0.0f, -60.0f};
    em.velocityJitter = {0.0f, 0.0f, 0.0f};
    em.gravity = 0.0f;
    em.dieOnGround = true;
    const auto e = s.spawn({0.0f, 0.0f, 10.0f});
    s.registry().emplace<scene::ParticleEmitter>(e, em);
    s.step(kDt);
    CHECK(s.registry().get<ParticlePool>(e).size() == 5u);
    run(s, 20); // 10 units at 1 per step
    CHECK(s.registry().get<ParticlePool>(e).size() == 0u);
}
