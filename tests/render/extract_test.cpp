// Extraction (roadmap M3.3, ARCHITECTURE.md §9.2): the scene's sprites reach the frame only
// through render::extract. The determinism golden runs the same seeded scene twice in two engines
// and requires identical frames, then compares with the committed PNG.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/det_math.hpp"
#include "render/atlas.hpp"
#include "sim/scene/scene.hpp"
#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <ostream>
#include <string>
#include <vector>

namespace {

namespace devart = obskur::devart;
namespace scene = obskur::scene;
using obskur::Engine;
using obskur::assets::Image;
using obskur::render::AtlasRegion;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

struct Walker {
    float heading = 0.0f; // radians
    float speed = 0.0f;   // world units per second
    int frame = 0;
    int dir = 0;
};

AtlasRegion sub(const AtlasRegion& sheet, glm::ivec2 pos, glm::ivec2 size) {
    AtlasRegion r = sheet;
    r.pos += pos;
    r.size = r.capacity = size;
    return r;
}

// A seeded scene: 12 flat tiles on the ground and 60 walkers that turn at random (the scene's Rng)
// and move with deterministic trig, animated by step count.
void buildScene(Engine& engine) {
    const devart::Output art = devart::generate(devart::kDefaultSeed);
    const auto regions = engine.atlas().add(std::vector<Image>{art.tiles, art.character});
    REQUIRE(regions[0].has_value());
    REQUIRE(regions[1].has_value());

    auto& images = engine.spriteImages();
    images.clear();
    const glm::ivec2 f = devart::kCharacterFrame;
    for (int dir = 0; dir < 4; ++dir) {
        for (int frame = 0; frame < devart::kCharacterFrames; ++frame) {
            images.push_back(sub(*regions[1], {frame * f.x, dir * f.y}, f));
        }
    }
    const auto firstTile = static_cast<std::uint32_t>(images.size());
    const glm::ivec2 tile{devart::kTileSize, devart::kTileSize};
    for (const auto& t : art.tileList) images.push_back(sub(*regions[0], t.pos, tile));

    engine.setScene(std::make_unique<scene::Scene>(scene::SceneDesc{.seed = 2026}));
    scene::Scene& s = engine.scene();
    auto& reg = s.registry();
    for (std::uint32_t i = 0; i < 12; ++i) {
        const auto e =
            s.spawn({static_cast<float>(i % 4) * 40.0f, static_cast<float>(i / 4) * 40.0f, 0.0f});
        reg.emplace<scene::Sprite>(e, scene::Sprite{.image = firstTile + i,
                                                    .pivot = {8, 8},
                                                    .kind = scene::SpriteKind::Flat});
    }
    for (int i = 0; i < 60; ++i) {
        obskur::Rng& rng = s.rng();
        const auto e = s.spawn({rng.uniform(-40.0f, 160.0f), rng.uniform(-40.0f, 160.0f), 0.0f});
        reg.emplace<scene::Sprite>(e, scene::Sprite{.pivot = {8, 23}});
        reg.emplace<Walker>(
            e, Walker{rng.uniform(0.0f, obskur::det::kTwoPi), rng.uniform(10.0f, 40.0f)});
    }
    s.systems().add(scene::Phase::Gameplay, "walk", [](scene::SystemContext& ctx) {
        for (auto [e, t, w, sprite] :
             ctx.registry.view<scene::Transform, Walker, scene::Sprite>().each()) {
            if (ctx.rng.chance(0.02f)) w.heading += ctx.rng.uniform(-1.5f, 1.5f);
            const glm::vec2 d = obskur::det::direction(w.heading);
            t.x += d.x * w.speed * ctx.dt;
            t.y += d.y * w.speed * ctx.dt;
            // Screen direction (§4.1): down-right is +x, down-left is +y.
            w.dir = d.x + d.y >= 0.0f ? 0 : 3;
            w.frame = static_cast<int>((ctx.step / 9) % devart::kCharacterFrames);
            sprite.image = static_cast<std::uint32_t>(w.dir * devart::kCharacterFrames + w.frame);
            sprite.flip = d.x < d.y ? 1 : 0;
        }
    });
}

} // namespace

TEST_CASE("golden: extraction is deterministic, two runs give identical frames") {
    std::vector<Image> frames;
    for (int run = 0; run < 2; ++run) {
        auto engine = obskur::test::makeRenderEngine(kDuskViolet);
        obskur::test::setCameraTopLeft(*engine, {-160.0f, -20.0f});
        buildScene(*engine);
        REQUIRE(engine->step(90));
        CHECK(engine->scene().stepCount() == 90u);
        CHECK(engine->renderStats().sceneSprites == 72u);
        CHECK(engine->renderStats().quads > 40u);
        CHECK(engine->renderStats().drawCalls == 1u);
        frames.push_back(engine->lastTarget());
        // Destroying a walker removes its sprite from the next frame.
        const auto view = engine->scene().registry().view<Walker>();
        engine->scene().destroyLater(*view.begin());
        REQUIRE(engine->step(1));
        CHECK(engine->renderStats().sceneSprites == 71u);
    }
    REQUIRE(frames[0].width == frames[1].width);
    CHECK(frames[0].pixels == frames[1].pixels);
    const auto golden = obskur::test::checkGolden("extract_determinism", frames[0], 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("extraction places scene sprites like the equivalent debug sprites") {
    // A billboard and a flat sprite from the scene must land exactly where billboardSprite and
    // flatSprite put them, with the same depth.
    std::vector<Image> frames;
    std::vector<std::vector<float>> depths;
    for (int pass = 0; pass < 2; ++pass) {
        auto engine = obskur::test::makeRenderEngine(kDuskViolet);
        const devart::Output art = devart::generate(devart::kDefaultSeed);
        const auto regions = engine->atlas().add(std::vector<Image>{art.character, art.tiles});
        const AtlasRegion hero = sub(*regions[0], {0, 0}, devart::kCharacterFrame);
        const AtlasRegion rug = sub(*regions[1], art.tileList[3].pos, {16, 16});
        const glm::vec3 heroFoot{40.0f, 30.0f, 0.0f};
        const glm::vec3 rugFoot{38.0f, 30.0f, 0.0f};
        if (pass == 0) {
            engine->debugSprites().push_back(
                obskur::flatSprite(obskur::snapToPixel(rugFoot) - glm::ivec2{8, 8}, 0.0f, rug));
            engine->debugSprites().push_back(obskur::billboardSprite(heroFoot, {8, 23}, hero));
        } else {
            engine->spriteImages() = {hero, rug};
            scene::Scene& s = engine->scene();
            const auto r = s.spawn(rugFoot);
            s.registry().emplace<scene::Sprite>(
                r, scene::Sprite{.image = 1, .pivot = {8, 8}, .kind = scene::SpriteKind::Flat});
            const auto h = s.spawn(heroFoot);
            s.registry().emplace<scene::Sprite>(h, scene::Sprite{.image = 0, .pivot = {8, 23}});
        }
        obskur::test::setCameraTopLeft(*engine, {-60.0f, -20.0f});
        REQUIRE(engine->step(1));
        frames.push_back(engine->lastTarget());
        depths.push_back(engine->lastTargetDepth());
    }
    CHECK(frames[0].pixels == frames[1].pixels);
    CHECK(depths[0] == depths[1]);
}
