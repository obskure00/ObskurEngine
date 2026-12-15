// Particles (roadmap M8.1, ARCHITECTURE.md §11): pixel and sprite particles drawn opaque (lit),
// translucent (blended) or emissive (unlit, blooming), at whole pixels and the same every run.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "render/quad.hpp"
#include "sim/particles/particles.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::scene::ParticleEmitter;
using obskur::scene::ParticleMode;
using obskur::scene::ParticlePool;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kFirefly{200, 255, 120, 255};
constexpr glm::u8vec4 kSpark{255, 140, 40, 255};

// A soft 4×4 puff in two frames (big, then small), for translucent smoke.
Image puff() {
    Image image(8, 4, {0, 0, 0, 0});
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const bool corner = (x == 0 || x == 3) && (y == 0 || y == 3);
            if (!corner) image.set(x, y, {200, 200, 210, 160});
            if (x >= 1 && x < 3 && y >= 1 && y < 3) image.set(4 + x, y, {200, 200, 210, 120});
        }
    }
    return image;
}

struct Scene {
    std::unique_ptr<obskur::Engine> engine;
    entt::entity fireflies = entt::null;
    entt::entity sparks = entt::null;
};

Scene particleScene() {
    Scene s;
    s.engine = obskur::test::makeRenderEngine(kSky);
    obskur::Engine& engine = *s.engine;
    obskur::test::setCameraTopLeft(engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(engine);
    obskur::scene::Environment& env = engine.scene().environment();
    env.lit = true;
    env.timeOfDay = 23.0f;
    env.moonIntensity = 0.35f;
    env.ambient = 0.3f;
    env.lightBands = 6;
    env.bloomIntensity = 1.0f;

    obskur::scene::Scene& scene = engine.scene();
    // Fireflies around the view: emissive pixels drifting slowly at knee height.
    ParticleEmitter ff;
    ff.ambient = true;
    ff.rate = 0.0f;
    ff.burst = 24;
    ff.area = {60.0f, 60.0f, 6.0f};
    ff.offset = {0.0f, 0.0f, 10.0f};
    ff.velocity = {0.0f, 0.0f, 0.0f};
    ff.velocityJitter = {4.0f, 4.0f, 1.0f};
    ff.gravity = 0.0f;
    ff.collide = false;
    ff.lifetime = 100.0f;
    ff.color = ff.colorEnd = kFirefly;
    ff.mode = ParticleMode::Emissive;
    ff.emissiveStrength = 2.0f;
    s.fireflies = scene.spawn({0, 0, 0});
    scene.registry().emplace<ParticleEmitter>(s.fireflies, ff);
    // Sparks thrown up from the lantern, falling and bouncing: lit pixels that cool to red.
    ParticleEmitter sp;
    sp.rate = 40.0f;
    sp.velocity = {0.0f, 0.0f, 40.0f};
    sp.velocityJitter = {14.0f, 14.0f, 10.0f};
    sp.gravity = -90.0f;
    sp.bounce = 0.4f;
    sp.lifetime = 1.5f;
    sp.color = kSpark;
    sp.colorEnd = {120, 30, 20, 255};
    sp.offset = {0.0f, 0.0f, 16.0f};
    s.sparks = scene.spawn(obskur::test::lit::kLanternFoot);
    scene.registry().emplace<ParticleEmitter>(s.sparks, sp);
    // Smoke rising by the hero: translucent puffs that shrink over their lives.
    const std::uint32_t image = engine.addSpriteImage("test/puff", puff(), nullptr);
    REQUIRE(image != ~std::uint32_t{0});
    ParticleEmitter smoke;
    smoke.image = image;
    smoke.frameSize = {4, 4};
    smoke.frames = 2;
    smoke.mode = ParticleMode::Translucent;
    smoke.rate = 12.0f;
    smoke.velocity = {0.0f, 0.0f, 14.0f};
    smoke.velocityJitter = {3.0f, 3.0f, 2.0f};
    smoke.gravity = 0.0f;
    smoke.collide = false;
    smoke.lifetime = 2.0f;
    smoke.color = {255, 255, 255, 255};
    smoke.colorEnd = {255, 255, 255, 40};
    const auto chimney = scene.spawn(obskur::test::lit::kHeroFoot + glm::vec3(-20, 0, 0));
    scene.registry().emplace<ParticleEmitter>(chimney, smoke);
    return s;
}

// Where a one-pixel particle at p draws, as extraction places it.
glm::ivec2 pixelOf(glm::vec3 p) {
    return obskur::render::billboardSpritePos(p, {0, 0}) -
           glm::ivec2(obskur::test::lit::kCameraTopLeft);
}

} // namespace

TEST_CASE("golden: fireflies, sparks and smoke") {
    Scene s = particleScene();
    REQUIRE(s.engine->step(90));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const auto& stats = s.engine->renderStats();
    CHECK(stats.particles > 40u);
    CHECK(stats.translucentQuads > 5u);
    const auto golden = obskur::test::checkGolden("particles", s.engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("particles render the same every run") {
    // One engine at a time: each owns the current GL context.
    const auto run = [](std::vector<float>* xs) {
        Scene s = particleScene();
        REQUIRE(s.engine->step(45));
        *xs = s.engine->scene().registry().get<ParticlePool>(s.sparks).x;
        return s.engine->lastTargetHash();
    };
    std::vector<float> xa, xb;
    const std::uint64_t a = run(&xa);
    const std::uint64_t b = run(&xb);
    CHECK(xa.size() > 10u);
    CHECK(xa == xb);
    CHECK(a == b);
}

TEST_CASE("emissive particles show their own colour at night; lit ones take the light") {
    Scene s = particleScene();
    s.engine->scene().environment().bloomIntensity = 0.0f; // the pixel itself, no halo
    REQUIRE(s.engine->step(20));
    const auto& reg = s.engine->scene().registry();
    const Image& out = s.engine->lastTarget();
    // Each firefly's pixel is its colour, unlit (the resolve encodes the same value back).
    const ParticlePool& ff = reg.get<ParticlePool>(s.fireflies);
    REQUIRE(ff.size() == 24u);
    int exact = 0;
    int seen = 0;
    for (std::size_t i = 0; i < ff.size(); ++i) {
        const glm::ivec2 p = pixelOf({ff.x[i], ff.y[i], ff.z[i]});
        if (p.x < 0 || p.y < 0 || p.x >= out.width || p.y >= out.height) continue;
        ++seen;
        const glm::u8vec4 c = out.at(p.x, p.y);
        exact += (std::abs(c.r - kFirefly.r) <= 2 && std::abs(c.g - kFirefly.g) <= 2 &&
                  std::abs(c.b - kFirefly.b) <= 2)
                     ? 1
                     : 0;
    }
    CHECK(seen > 10);
    CHECK(exact >= seen - 3); // the few others are behind the hero, the lantern or the plateau
    // Sparks clear of the lantern are darker than their colour: the night lights them.
    const ParticlePool& sp = reg.get<ParticlePool>(s.sparks);
    const glm::vec3 lamp = obskur::test::lit::kLanternFoot;
    int lit = 0;
    int dim = 0;
    for (std::size_t i = 0; i < sp.size(); ++i) {
        if (sp.z[i] < lamp.z + 21.0f) continue; // above the lantern, clear of its glass
        ++lit;
        const glm::ivec2 p = pixelOf({sp.x[i], sp.y[i], sp.z[i]});
        dim += out.at(p.x, p.y).r < 200 ? 1 : 0;
    }
    CHECK(lit > 3);
    CHECK(dim >= lit - 1);
}
