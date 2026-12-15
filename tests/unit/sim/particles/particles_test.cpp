// Particles (roadmap M8.1, ARCHITECTURE.md §11): spawning, motion, ground collision, ambient
// emitters, determinism and extraction.

#include "render/extract.hpp"
#include "sim/particles/particles.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace obskur;
using scene::ParticleEmitter;
using scene::ParticleMode;
using scene::ParticlePool;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// An emitter whose particles start exactly at the foot point and keep still unless told.
ParticleEmitter still() {
    ParticleEmitter em;
    em.rate = 0.0f;
    em.lifetime = 100.0f;
    em.lifetimeJitter = 0.0f;
    em.velocity = {0.0f, 0.0f, 0.0f};
    em.velocityJitter = {0.0f, 0.0f, 0.0f};
    em.gravity = 0.0f;
    em.collide = false;
    return em;
}

entt::entity emitter(scene::Scene& s, glm::vec3 at, const ParticleEmitter& em) {
    const auto e = s.spawn(at);
    s.registry().emplace<ParticleEmitter>(e, em);
    return e;
}

void run(scene::Scene& s, int steps) {
    for (int i = 0; i < steps; ++i) s.step(kDt);
}

} // namespace

TEST_CASE("particles: rate, burst, lifetime and the cap") {
    scene::Scene s;
    ParticleEmitter em = still();
    em.rate = 30.0f;
    em.burst = 5;
    const auto e = emitter(s, {0, 0, 0}, em);
    s.step(kDt);
    CHECK(scene::particleCount(s) == 5u); // the burst, and half a particle owed
    run(s, 59);
    CHECK(scene::particleCount(s) == 35u); // + 30 per second
    CHECK(s.registry().get<ParticlePool>(e).size() == 35u);

    s.registry().get<ParticleEmitter>(e).maxParticles = 40;
    run(s, 60);
    CHECK(scene::particleCount(s) == 40u);

    // Short lives end; a disabled emitter spawns nothing new.
    auto& live = s.registry().get<ParticleEmitter>(e);
    live.enabled = false;
    scene::Scene t;
    ParticleEmitter brief = still();
    brief.burst = 10;
    brief.lifetime = 0.5f;
    emitter(t, {0, 0, 0}, brief);
    run(t, 29);
    CHECK(scene::particleCount(t) == 10u);
    run(t, 2);
    CHECK(scene::particleCount(t) == 0u);
    run(s, 10);
    CHECK(scene::particleCount(s) == 40u);
}

TEST_CASE("particles: gravity, drag, wind and ground bounces") {
    scene::Scene s;
    ParticleEmitter fall = still();
    fall.burst = 1;
    fall.gravity = -60.0f;
    fall.collide = true;
    fall.bounce = 0.0f;
    const auto a = emitter(s, {0, 0, 20}, fall);
    ParticleEmitter drift = still();
    drift.burst = 1;
    drift.velocity = {30.0f, 0.0f, 0.0f};
    drift.drag = 2.0f;
    const auto b = emitter(s, {0, 0, 50}, drift);
    ParticleEmitter blown = still();
    blown.burst = 1;
    blown.wind = 4.0f;
    const auto c = emitter(s, {0, 0, 50}, blown);
    s.environment().windX = 12.0f;
    s.environment().windY = -6.0f;
    s.environment().windGust = 0.0f; // a steady wind

    s.step(kDt); // spawned
    run(s, 120);
    const auto& pa = s.registry().get<ParticlePool>(a);
    REQUIRE(pa.size() == 1u);
    CHECK(pa.z[0] == 0.0f); // landed on z = 0 (no map) and stays there
    CHECK(pa.vz[0] == 0.0f);

    const auto& pb = s.registry().get<ParticlePool>(b);
    CHECK(pb.vx[0] < 1.0f); // drag slowed it from 30
    CHECK(pb.x[0] > 10.0f);
    CHECK(pb.x[0] < 30.0f);

    const auto& pc = s.registry().get<ParticlePool>(c);
    CHECK(pc.vx[0] == doctest::Approx(12.0f).epsilon(0.01)); // carried by the wind
    CHECK(pc.vy[0] == doctest::Approx(-6.0f).epsilon(0.01));

    // A bouncy one comes back up after touching the ground.
    scene::Scene t;
    ParticleEmitter ball = fall;
    ball.bounce = 0.8f;
    const auto d = emitter(t, {0, 0, 20}, ball);
    float lowest = 100.0f;
    bool rose = false;
    float last = 20.0f;
    for (int i = 0; i < 120; ++i) {
        t.step(kDt);
        const auto& p = t.registry().get<ParticlePool>(d);
        lowest = std::min(lowest, p.z[0]);
        if (lowest == 0.0f && p.z[0] > last) rose = true;
        last = p.z[0];
    }
    CHECK(lowest == 0.0f);
    CHECK(rose);
}

TEST_CASE("particles: ambient emitters spawn around the view and drop what drifts away") {
    scene::Scene s;
    s.setViewCentre({40.0f, -10.0f});
    const glm::vec3 c = scene::viewCentreAt(s, 8.0f);
    // The projection of the point is the view centre.
    CHECK(c.x - c.y == doctest::Approx(40.0f));
    CHECK((c.x + c.y) * 0.5f - c.z == doctest::Approx(-10.0f));

    ParticleEmitter em = still();
    em.ambient = true;
    em.burst = 200;
    em.area = {30.0f, 30.0f, 0.0f};
    em.offset = {0.0f, 0.0f, 8.0f};
    const auto e = emitter(s, {500, 500, 0}, em); // its own position does not matter
    s.step(kDt);
    const auto& pool = s.registry().get<ParticlePool>(e);
    REQUIRE(pool.size() == 200u);
    for (std::size_t i = 0; i < pool.size(); ++i) {
        CHECK(std::abs(pool.x[i] - c.x) <= 30.0f);
        CHECK(std::abs(pool.y[i] - c.y) <= 30.0f);
        CHECK(pool.z[i] == 8.0f);
    }
    // The view moves far away: they all fall out of the box and end.
    s.setViewCentre({400.0f, 300.0f});
    s.step(kDt);
    CHECK(s.registry().get<ParticlePool>(e).size() == 0u);
}

TEST_CASE("particles: deterministic, on their own random stream and out of the state hash") {
    const auto make = [](scene::Scene& s, bool withParticles) {
        if (!withParticles) return;
        ParticleEmitter em;
        em.rate = 200.0f;
        em.area = {10.0f, 10.0f, 2.0f};
        emitter(s, {0, 0, 4}, em);
    };
    scene::Scene a({.seed = 9}), b({.seed = 9}), plain({.seed = 9});
    make(a, true);
    make(b, true);
    make(plain, false);
    std::uint32_t ra = 0, rp = 0;
    a.systems().add(scene::Phase::Gameplay, "roll",
                    [&](scene::SystemContext& ctx) { ra = ctx.rng.nextU32(); });
    plain.systems().add(scene::Phase::Gameplay, "roll",
                        [&](scene::SystemContext& ctx) { rp = ctx.rng.nextU32(); });
    for (int i = 0; i < 90; ++i) {
        a.step(kDt);
        b.step(kDt);
        plain.step(kDt);
        CHECK(ra == rp); // particles never draw from the scene's Rng
    }
    const auto& pa = *a.registry().view<ParticlePool>().begin();
    const auto& qa = a.registry().get<ParticlePool>(pa);
    const auto& qb = b.registry().get<ParticlePool>(*b.registry().view<ParticlePool>().begin());
    REQUIRE(qa.size() == qb.size());
    CHECK(qa.size() > 100u);
    CHECK(qa.x == qb.x);
    CHECK(qa.z == qb.z);
    CHECK(qa.vy == qb.vy);
    // Particle positions are not simulation state.
    const std::uint64_t before = scene::stateHash(a);
    a.registry().get<ParticlePool>(pa).x[0] += 5.0f;
    CHECK(scene::stateHash(a) == before);
}

TEST_CASE("particles: 10k live in one pool, and a removed emitter takes its pool") {
    scene::Scene s;
    ParticleEmitter em = still();
    em.burst = 12000;
    em.maxParticles = 20000;
    em.area = {200.0f, 200.0f, 50.0f};
    em.velocityJitter = {10.0f, 10.0f, 10.0f};
    em.gravity = -30.0f;
    em.collide = true;
    const auto e = emitter(s, {0, 0, 60}, em);
    run(s, 10);
    CHECK(scene::particleCount(s) == 12000u);
    s.registry().remove<ParticleEmitter>(e);
    s.step(kDt);
    CHECK_FALSE(s.registry().all_of<ParticlePool>(e));
    CHECK(scene::particleCount(s) == 0u);
}

TEST_CASE("particles: extraction draws pixels and frames, by mode, with the colour over life") {
    scene::Scene s;
    ParticleEmitter px = still();
    px.burst = 1;
    px.color = {255, 0, 0, 255};
    px.colorEnd = {0, 0, 255, 255};
    px.lifetime = 2.0f;
    emitter(s, {0, 0, 0}, px);
    ParticleEmitter glow = px;
    glow.mode = ParticleMode::Emissive;
    glow.emissiveStrength = 2.0f;
    emitter(s, {16, 0, 0}, glow);
    ParticleEmitter smoke = px;
    smoke.mode = ParticleMode::Translucent;
    smoke.image = 0;
    smoke.frameSize = {4, 4};
    smoke.frames = 2;
    emitter(s, {0, 16, 0}, smoke);
    s.step(kDt);
    run(s, 61); // just past halfway through their lives

    render::AtlasRegion pixel;
    pixel.pos = {100, 100};
    pixel.size = pixel.capacity = {1, 1};
    render::AtlasRegion sheet;
    sheet.pos = {0, 0};
    sheet.size = sheet.capacity = {8, 4};
    const std::vector<render::AtlasRegion> images{sheet};
    FrameArena arena;
    render::RenderList list;
    const auto stats = render::extract(
        s, {.origin = {-64, -64}, .target = {128, 128}, .images = images, .pixel = pixel}, arena,
        list);
    CHECK(stats.particles == 3u);
    REQUIRE(list.quads(render::Layer::Opaque).size() == 2u);
    REQUIRE(list.quads(render::Layer::Translucent).size() == 1u);
    const auto& red = list.quads(render::Layer::Opaque)[0];
    CHECK(render::uvSize(red) == glm::ivec2(1, 1));
    CHECK(red.uv[0] == 100);
    const glm::u8vec4 mid = render::unpackTint(red.tint);
    CHECK(mid.r == 125); // just past halfway from red to blue
    CHECK(mid.b == 130);
    CHECK((red.flags & render::kFlagUnlit) == 0u);
    const auto& lit = list.quads(render::Layer::Opaque)[1];
    CHECK((lit.flags & render::kFlagUnlit) != 0u);
    CHECK(render::glowStrength(lit.glow) == doctest::Approx(2.0f));
    const auto& frame = list.quads(render::Layer::Translucent)[0];
    CHECK(render::uvSize(frame) == glm::ivec2(4, 4));
    CHECK(frame.uv[0] == 4); // the second frame in the second half of its life
    CHECK(frame.rect[2] == 4);

    // Without a pixel region, pixel particles are skipped.
    list.clear();
    arena.reset();
    const auto none = render::extract(
        s, {.origin = {-64, -64}, .target = {128, 128}, .images = images}, arena, list);
    CHECK(none.particles == 1u);
}
