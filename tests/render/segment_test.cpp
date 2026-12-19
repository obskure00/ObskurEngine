// Segment uprights (roadmap M4.6, ARCHITECTURE.md §4.6): a fence running diagonally across the
// ground (along x + 2y = 184, with a gap), drawn as repeated sections on the vertical plane
// through its segment. A character stands behind it, in the gap and in front of it.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "sim/anim/composition.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/cutaway.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <ostream>
#include <string>

namespace {

using obskur::assets::Image;
using namespace obskur::test::tiles;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kPost{90, 60, 40, 255};
constexpr glm::u8vec4 kRail{150, 110, 70, 255};

// One fence section for a step of (8, −4) in the world: (12, 2) on screen. A post at the start
// (pivot (0, 15) on its foot) and two rails that drop 2 pixels over the 12.
Image fenceSection() {
    Image image(12, 18);
    for (int y = 0; y < 16; ++y) {
        if (y >= 2) {
            image.set(0, y, kPost);
            image.set(1, y, kPost);
        }
    }
    for (int x = 0; x < 12; ++x) {
        const int drop = (x + 3) / 6;
        image.set(x, 5 + drop, kRail);
        image.set(x, 10 + drop, kRail);
    }
    return image;
}

const char* const kNames[] = {"segment_fence_behind", "segment_fence_gap", "segment_fence_front"};
const glm::vec3 kHero[] = {{64.0f, 48.0f, 0.0f}, {96.0f, 44.0f, 0.0f}, {80.0f, 64.0f, 0.0f}};

} // namespace

TEST_CASE("golden: a character behind, in the gap of and in front of a diagonal fence") {
    for (int shot = 0; shot < 3; ++shot) {
        CAPTURE(shot);
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, {-80.0f, 0.0f});
        obskur::gfx::resetDebugCounters();
        const Tiles tiles(*engine);
        engine->setTerrain(obskur::world::TileMap({.size = {10, 10}}), Tiles::style(),
                           tiles.regions);

        auto fence = engine->assets().add<Image>("fence", fenceSection());
        auto& scene = engine->scene();
        auto& reg = scene.registry();
        const auto piece = [&](glm::vec3 foot, glm::vec2 b) {
            const entt::entity e = scene.spawn(foot);
            reg.emplace<obskur::scene::Sprite>(
                e, obskur::scene::Sprite{.image = fence.id(),
                                         .pivot = {0, 15},
                                         .kind = obskur::scene::SpriteKind::Segment});
            reg.emplace<obskur::scene::SegmentProp>(
                e, obskur::scene::SegmentProp{.b = b, .section = 8.944272f, .height = 12.0f});
        };
        piece({40.0f, 72.0f, 0.0f}, {48.0f, -24.0f}); // six sections
        piece({104.0f, 40.0f, 0.0f}, {32.0f, -16.0f}); // four sections, after a 16-unit gap

        const Image hero = makeHero({220, 60, 60, 255});
        const auto r = engine->atlas().add(hero);
        REQUIRE(r.has_value());
        engine->debugSprites().push_back(obskur::billboardSprite(kHero[shot], {8, 23}, *r));
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(kNames[shot], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);

        const glm::ivec2 origin = engine->cameraView().origin;
        const auto at = [&](glm::ivec2 w) {
            return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
        };
        const auto heroPixel = [&](glm::ivec2 screen) {
            // The hero's texel drawn at a screen pixel: its pivot texel lands on the row above
            // the foot pixel's corner (billboardSprite).
            const glm::ivec2 foot{int(kHero[shot].x - kHero[shot].y),
                                  int((kHero[shot].x + kHero[shot].y) / 2 - kHero[shot].z)};
            return hero.at(screen.x - foot.x + 8, screen.y - foot.y + 24);
        };
        if (shot == 0) {
            // Behind: the fence's lower rail crosses the hero (foot (16, 56)) and hides it.
            // The section starting at (56, 64) (screen (−8, 60)) draws its lower rail at
            // rows 50–52 on screen.
            const glm::ivec2 p{16, 51};
            CHECK(at(p) != heroPixel(p));
        } else if (shot == 2) {
            // In front: the hero (foot (16, 72)) covers the rails behind it.
            const glm::ivec2 p{16, 59};
            CHECK(at(p) == heroPixel(p));
        }
    }
}

TEST_CASE("saddle: both layers cross a fence and chapel arch as one silhouette") {
    using namespace obskur;
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto e = test::makeRenderEngine(kSky);
    auto& assets = e->assets();
    REQUIRE(assets.vfs().mount(src / "games/river"));
    const auto horse = assets.loadNow<anim::SpriteSheet>("sprites/rider.json");
    const auto knight = assets.loadNow<anim::SpriteSheet>("sprites/knight.json");
    REQUIRE(horse.ready());
    REQUIRE(knight.ready());
    auto& world = e->scene();
    auto& reg = world.registry();
    auto fence = assets.add<Image>("test-rail", fenceSection());
    std::vector<glm::vec3> path;
    SUBCASE("diagonal rails") {
        test::setCameraTopLeft(*e, {-80, 0});
        const auto rail = world.spawn({40, 72, 0});
        reg.emplace<scene::Sprite>(rail, scene::Sprite{.image = fence.id(),
                                                       .pivot = {0, 15},
                                                       .kind = scene::SpriteKind::Segment});
        reg.emplace<scene::SegmentProp>(
            rail, scene::SegmentProp{.b = {48, -24}, .section = 8.944272f, .height = 12.f});
        for (int i = -16; i <= 24; i += 2) path.emplace_back(72.f + float(i), 56.f + float(i), 0.f);
    }
    SUBCASE("arched opening") {
        REQUIRE(assets.vfs().mount(src / "tests/fixtures/chapel"));
        REQUIRE(e->loadMap("bell.tmj"));
        assets.waitAll();
        test::setCameraTopLeft(*e, {-160, 72});
        for (int i = -36; i <= 36; i += 2) path.emplace_back(184.f, 192.f + float(i), 0.f);
    }
    REQUIRE(e->step(2));
    const auto baseline = e->lastTarget();
    const auto actor = world.spawn(path.front());
    reg.emplace<scene::Sprite>(actor);
    auto& a = reg.emplace<anim::Animator>(actor);
    a.sheet = horse.id();
    a.direction = anim::Direction::E;
    reg.emplace<anim::Saddle>(actor).rider = knight.id();
    auto& control = reg.emplace<scene::PlayerControl>(actor);
    control.moving = true;
    const auto flat = world.spawn(path.front());
    reg.emplace<scene::Sprite>(flat).visible = false;
    int least = 100000, most = 0;
    for (const auto foot : path) {
        world.teleport(actor, foot);
        world.teleport(flat, foot);
        auto& sprite = reg.get<scene::Sprite>(actor);
        auto& reference = reg.get<scene::Sprite>(flat);
        sprite.visible = true;
        reference.visible = false;
        REQUIRE(e->step(1));
        const auto paired = e->lastTarget();
        const auto& layers = reg.get<scene::SpriteLayers>(actor);
        auto doll = anim::paperDoll(assets, *horse, anim::currentFrame(a, *horse), a.direction,
                                    sprite, layers, world.palette());
        REQUIRE(doll.warnings.empty());
        REQUIRE(doll.order.size() == 2);
        // A single flattened quad cannot have a seam. Compare the entire
        // occluded image against that independent depth reference.
        const auto fused = assets.add<Image>(
            "fused-" + std::to_string(anim::currentFrame(a, *horse)), std::move(doll.image));
        reference.image = fused.id();
        reference.pivot = doll.pivot;
        sprite.visible = false;
        reference.visible = true;
        REQUIRE(e->step(1));
        CHECK(e->lastTarget() == paired);
        int visible = 0;
        for (int y = 0; y < paired.height; ++y)
            for (int x = 0; x < paired.width; ++x)
                if (paired.at(x, y) != baseline.at(x, y)) ++visible;
        least = std::min(least, visible);
        most = std::max(most, visible);
    }
    CHECK(most > least + 50);
}

TEST_CASE("chapel kit: a rider crosses both gates along the clear opening") {
    using namespace obskur;
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    for (bool up : {false, true}) {
        CAPTURE(up);
        auto e = test::makeRenderEngine(kSky);
        REQUIRE(e->assets().vfs().mount(src / "games/courtyard"));
        REQUIRE(e->assets().vfs().mount(src / "tests/fixtures/chapel"));
        REQUIRE(e->loadMap(up ? "vine.tmj" : "bell.tmj"));
        auto rider = e->assets().loadNow<Image>("sprites/rider.png");
        REQUIRE(rider.ready());
        e->assets().waitAll();
        auto& world = e->scene();
        auto& reg = world.registry();
        const glm::vec2 along = up ? glm::vec2(0, -1) : glm::vec2(1, 0);
        const glm::vec2 across = up ? glm::vec2(1, 0) : glm::vec2(0, 1);
        const glm::vec2 start = up ? glm::vec2(192, 256) : glm::vec2(128, 192);
        const float jamb = up ? 48.f : 32.f;
        const auto opening = start + (jamb + 24.f) * along;
        const auto hit = [&](glm::vec2 p) {
            return world.physics().castRay(p - 8.f * across, p + 8.f * across, 12).has_value();
        };
        for (int i = 1; i < 32; ++i) {
            CHECK(hit(start + float(i) * along));
            CHECK(hit(start + (jamb + 48 + float(i)) * along));
        }
        for (int i = 1; i < 48; ++i) CHECK_FALSE(hit(start + (jamb + float(i)) * along));
        test::setCameraTopLeft(*e, {-160, 72});
        REQUIRE(e->step(2));
        const auto baseline = e->lastTarget();
        const auto from = opening - (jamb + 12) * along - 12.f * across;
        const auto actor = world.spawn({from, 0});
        auto& sprite = reg.emplace<scene::Sprite>(actor);
        sprite.image = rider.id();
        sprite.pivot = {20, 34};
        auto& body = reg.emplace<physics::Body>(actor, physics::Body{.radius = 5, .height = 26});
        auto position = [&] {
            const auto& t = reg.get<scene::Transform>(actor);
            return glm::vec2(t.x, t.y);
        };
        auto visible = [&] {
            int n = 0;
            for (int y = 0; y < 180; ++y)
                for (int x = 0; x < 320; ++x)
                    if (baseline.at(x, y) != e->lastTarget().at(x, y)) ++n;
            return n;
        };
        REQUIRE(e->step(2));
        const int hidden = visible();
        CAPTURE(hidden);
        int previous = hidden;
        const auto advance = [&](glm::vec2 dir, int steps) {
            for (int i = 0; i < steps; ++i) {
                const auto before = position();
                body.velocity = dir * 60.f;
                REQUIRE(e->step(1));
                CHECK(glm::length(position() - before - dir) < .05f);
                // One projected step can uncover a strip, never the whole rider at a seam.
                const int now = visible();
                CHECK(std::abs(now - previous) < 90);
                previous = now;
            }
        };
        advance(along, int(jamb) + 12);
        advance(across, 12);
        const auto golden = test::checkGolden(up ? "chapel_vine" : "chapel_bell", e->lastTarget(),
                                              0, test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        CHECK(glm::length(position() - opening) < .2f);
        advance(across, 36);
        CHECK(visible() > hidden + 100);
    }
}

TEST_CASE("interiors: crossing the chapel threshold restores roofs and keeps the walls solid") {
    using namespace obskur;
    auto e = test::makeRenderEngine(kSky);
    REQUIRE(e->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) /
                                    "tests/fixtures/chapel"));
    REQUIRE(e->loadMap("interior.tmj"));
    e->assets().waitAll();
    auto& level = e->scene();
    auto& reg = level.registry();
    const auto actor = level.spawn({184, 202, 0});
    level.follow(actor);
    auto verify = [&](bool roof, bool wall) {
        REQUIRE(e->step(2));
        int count = 0;
        for (auto [part, id, cut, sprite] :
             reg.view<scene::PersistentId, scene::Cutaway, scene::Sprite>().each()) {
            ++count;
            REQUIRE(cut.rooms.size() == 1);
            CHECK_FALSE(cut.hides({184, 152}, 1));
            CHECK(sprite.visible);
            const bool drawn = std::ranges::any_of(e->pickEntries(), [&](const auto& p) {
                return p.entity == entt::to_integral(part);
            });
            const bool isRoof = id.object == 3 || id.object == 6 || id.object == 9;
            CHECK(drawn == (isRoof ? roof : wall));
        }
        CHECK(count == 12);
        CHECK(level.physics().castRay({136, 182}, {136, 202}, 12).has_value());
    };
    verify(true, true);
    level.teleport(actor, {184, 191, 0});
    verify(false, true);
    level.teleport(actor, {184, 152, 0});
    verify(false, false);
    level.teleport(actor, {184, 176, 0});
    verify(false, true);
    level.teleport(actor, {184, 192, 0});
    verify(true, true);
    level.teleport(actor, {184, 152, 0});
    verify(false, false);
    reg.destroy(actor);
    verify(true, true);
}

TEST_CASE("interiors: malformed rooms cannot hide members of a valid chapel") {
    using namespace obskur;
    auto e = test::makeRenderEngine(kSky);
    auto& files = e->assets().vfs();
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/chapel"));
    auto tiled = world::parseTiledMap(*files.readText("interior.tmj"), "interior.tmj",
                                      [&](std::string_view file) { return files.read(file); });
    REQUIRE(tiled);
    for (auto& obj : tiled->objects) {
        if (obj.name == "Nave") obj.rotation = 90;
        if (obj.name == "Aisle") obj.properties.clear();
    }
    auto& level = e->scene();
    level.setMap(world::buildTileMap(*tiled).map);
    const auto instance = scene::instantiateMap(level, *tiled, {}, {.assets = &e->assets()});
    REQUIRE_FALSE(instance.handles.empty());
    CHECK(level.registry().view<scene::Cutaway>().empty());
}
