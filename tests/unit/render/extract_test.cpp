#include "render/extract.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/particles/particles.hpp"
#include "sim/scene/cutaway.hpp"
#include "sim/scene/scene.hpp"
#include "support/alloc_counter.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using obskur::FrameArena;
using render::AtlasRegion;
using render::ExtractDesc;
using render::RenderList;

namespace {

AtlasRegion region(int w, int h) {
    AtlasRegion r;
    r.page = 0;
    r.pos = {0, 0};
    r.size = r.capacity = {w, h};
    return r;
}

} // namespace

TEST_CASE("extract interpolates, snaps and places sprites by kind") {
    scene::Scene s;
    const std::vector<AtlasRegion> images{region(16, 24), region(32, 16)};
    const auto hero = s.spawn({0.0f, 0.0f, 0.0f});
    s.registry().emplace<scene::Sprite>(hero, scene::Sprite{.image = 0, .pivot = {8, 23}});
    // One step moves the hero 10 units east: the previous copy stays at 0.
    s.systems().add(scene::Phase::Gameplay, "move", [](scene::SystemContext& ctx) {
        for (auto [e, t] : ctx.registry.view<scene::Transform>().each()) t.x += 10.0f;
    });
    s.step(1.0f / 60.0f);

    FrameArena arena;
    RenderList list;
    const ExtractDesc base{.origin = {-100, -100}, .target = {200, 200}, .images = images};
    for (const float alpha : {0.0f, 0.5f, 1.0f}) {
        list.clear();
        arena.reset();
        ExtractDesc d = base;
        d.alpha = alpha;
        const auto stats = render::extract(s, d, arena, list);
        CHECK(stats.quads == 1u);
        REQUIRE(list.quads().size() == 1u);
        const glm::vec3 foot = render::interpolate({0, 0, 0}, {10, 0, 0}, alpha);
        CHECK(foot.x == doctest::Approx(10.0f * alpha));
        const glm::ivec2 expected = render::billboardSpritePos(foot, {8, 23}) - d.origin;
        const auto& q = list.quads()[0];
        CHECK(q.rect[0] == expected.x);
        CHECK(q.rect[1] == expected.y);
        CHECK(render::surfaceKind(q) == render::SurfaceKind::Upright);
        const NearnessPlane plane = billboardPlaneAtFoot(foot);
        CHECK(q.plane[2] == doctest::Approx(plane.c + kUprightBias));
    }

    // Flat, south and east kinds get their planes at the foot point.
    const auto rug = s.spawn({16.0f, 16.0f, 8.0f});
    s.registry().emplace<scene::Sprite>(
        rug, scene::Sprite{.image = 1, .pivot = {16, 8}, .kind = scene::SpriteKind::Flat});
    const auto wall = s.spawn({0.0f, 32.0f, 0.0f});
    s.registry().emplace<scene::Sprite>(
        wall, scene::Sprite{.image = 1, .kind = scene::SpriteKind::SouthFace, .depthBias = 2.0f});
    list.clear();
    arena.reset();
    render::extract(s, base, arena, list);
    REQUIRE(list.quads().size() == 3u);
    const auto& flat = list.quads()[1]; // entity order: hero, rug, wall
    CHECK(render::surfaceKind(flat) == render::SurfaceKind::Flat);
    CHECK(flat.plane[2] == doctest::Approx(flatPlane(8.0f).c));
    const glm::ivec2 flatPos = snapToPixel({16.0f, 16.0f, 8.0f}) - glm::ivec2{16, 8} - base.origin;
    CHECK(flat.rect[0] == flatPos.x);
    CHECK(flat.rect[1] == flatPos.y);
    const auto& south = list.quads()[2];
    CHECK(south.plane[2] == doctest::Approx(southFacePlane(32.0f).c + kUprightBias + 2.0f));
}

TEST_CASE("extract culls, skips, hides and orders by layer and entity id") {
    scene::Scene s;
    const std::vector<AtlasRegion> images{region(8, 8)};
    auto& reg = s.registry();
    // Created in an order that differs from storage order after removals.
    std::vector<entt::entity> es;
    for (int i = 0; i < 6; ++i) es.push_back(s.spawn({static_cast<float>(i) * 4.0f, 0.0f, 0.0f}));
    reg.emplace<scene::Sprite>(es[5], scene::Sprite{.pivot = {4, 7}});
    reg.emplace<scene::Sprite>(es[1], scene::Sprite{.pivot = {4, 7}, .overlay = true});
    reg.emplace<scene::Sprite>(es[3], scene::Sprite{.pivot = {4, 7}});
    reg.emplace<scene::Sprite>(es[0], scene::Sprite{.pivot = {4, 7}, .visible = false});
    reg.emplace<scene::Sprite>(es[2], scene::Sprite{.image = 7}); // no such image
    const auto far = s.spawn({5000.0f, 0.0f, 0.0f});
    reg.emplace<scene::Sprite>(far, scene::Sprite{});

    FrameArena arena;
    RenderList list;
    const auto stats = render::extract(
        s, {.origin = {-50, -50}, .target = {100, 100}, .images = images}, arena, list);
    CHECK(stats.sprites == 5u); // the hidden one is not counted
    CHECK(stats.skipped == 1u);
    CHECK(stats.culled == 1u);
    CHECK(stats.quads == 3u);
    REQUIRE(list.quads(render::Layer::Opaque).size() == 2u);
    REQUIRE(list.quads(render::Layer::Overlay).size() == 1u);
    // es[3] before es[5]: by entity id, not by the order the sprites were added.
    const glm::ivec2 p3 = render::billboardSpritePos({12, 0, 0}, {4, 7}) + glm::ivec2{50, 50};
    CHECK(list.quads()[0].rect[0] == p3.x);
}

TEST_CASE("extract allocates nothing from the heap in steady frames") {
    scene::Scene s;
    const std::vector<AtlasRegion> images{region(16, 24), region(8, 8)};
    for (int i = 0; i < 2000; ++i) {
        const auto e =
            s.spawn({s.rng().uniform(0.0f, 400.0f), s.rng().uniform(0.0f, 400.0f), 0.0f});
        s.registry().emplace<scene::Sprite>(
            e, scene::Sprite{.image = static_cast<std::uint32_t>(i % 2),
                             .pivot = {4, 7},
                             .overlay = i % 10 == 0});
    }
    s.systems().add(scene::Phase::Gameplay, "drift", [](scene::SystemContext& ctx) {
        for (auto [e, t] : ctx.registry.view<scene::Transform>().each()) {
            t.x += ctx.rng.uniform(-2.0f, 2.0f);
            t.y += ctx.rng.uniform(-2.0f, 2.0f);
        }
    });
    FrameArena arena(1024); // starts too small: warm-up grows it
    RenderList list;
    const auto frame = [&](float alpha) {
        list.clear();
        arena.reset();
        return render::extract(
            s, {.origin = {-200, -100}, .target = {640, 360}, .alpha = alpha, .images = images},
            arena, list);
    };
    frame(1.0f);
    frame(1.0f); // the merged arena block now holds the largest frame
    s.step(1.0f / 60.0f);
    obskur::test::AllocationScope scope;
    std::size_t quads = 0;
    for (int f = 0; f < 10; ++f) quads += frame(static_cast<float>(f) / 10.0f).quads;
    CHECK(scope.count() == 0u);
    CHECK(quads > 0u);
}

TEST_CASE("native density scales segment spacing, particle feet and reflection reach") {
    scene::Scene s;
    auto& reg = s.registry();
    const auto rail = s.spawn({20, 20, 2});
    reg.emplace<scene::Sprite>(
        rail, scene::Sprite{.pivot = {0, 7}, .kind = scene::SpriteKind::Segment, .depthBias = 2});
    reg.emplace<scene::SegmentProp>(rail, scene::SegmentProp{.b = {16, 0}, .section = 8});
    const std::vector<AtlasRegion> images{region(32, 16)};
    FrameArena arena;
    RenderList list;
    const ExtractDesc desc{.origin = {-10, 0},
                           .target = {200, 200},
                           .images = images,
                           .pixel = region(1, 1),
                           .artPixelsPerUnit = 4};
    render::extract(s, desc, arena, list);
    REQUIRE(list.quads().size() == 2);
    const auto& a = list.quads()[0];
    const auto& b = list.quads()[1];
    CHECK(a.rect[0] == 10);
    CHECK(a.rect[1] == 65);
    CHECK(b.rect[0] - a.rect[0] == 32);
    CHECK(b.rect[1] - a.rect[1] == 16);
    CHECK(a.plane[2] == doctest::Approx(southFacePlane(80).c + kUprightBias + 8));
    CHECK(reg.get<scene::Transform>(rail).x == 20);
    reg.destroy(rail);
    auto emitter = s.spawn({0, 0, 0});
    reg.emplace<scene::ParticleEmitter>(emitter);
    auto& pool = reg.emplace<scene::ParticlePool>(emitter);
    pool.x = pool.prevX = {25};
    pool.y = pool.prevY = {15};
    pool.z = pool.prevZ = {4};
    pool.age = {0};
    pool.life = {1};
    list.clear();
    arena.reset();
    render::extract(s, desc, arena, list);
    REQUIRE(list.quads().size() == 1);
    auto at = render::billboardSpritePos({100, 60, 16}, {0, 0}) - desc.origin;
    CHECK(list.quads()[0].rect[0] == at.x);
    CHECK(list.quads()[0].rect[1] == at.y);
    s.environment().reflectDepth = 6;
    auto mirror = render::reflectionQuad({20, 10}, {8, 15}, images.front(), 0, s.environment(),
                                         desc.target, 4);
    REQUIRE(mirror);
    CHECK(mirror->rect[3] == 16 + 2 * 6 * 4);
}

TEST_CASE("extract resolves split body, pick and equipment using the same source frame") {
    scene::Scene s;
    const auto hero = s.spawn({0, 0, 0});
    auto& sprite = s.registry().emplace<scene::Sprite>(hero);
    sprite.image = 5;
    sprite.srcPos = {3072, 16};
    sprite.srcSize = {12, 16};
    auto& layer = s.registry().emplace<scene::SpriteLayers>(hero).layers.emplace_back();
    layer.image = 6;
    render::SplitSheets sheets;
    const render::FrameRect rect{3072, 16, 12, 16};
    sheets[5][rect] = {.page = 1, .pos = {4, 5}, .size = {12, 16}};
    sheets[6][rect] = {.page = 3, .pos = {9, 2}, .size = {12, 16}};
    FrameArena arena;
    RenderList list;
    std::vector<render::PickEntry> picks;
    ExtractDesc desc{.target = {100, 100}, .picks = &picks, .sheets = &sheets};
    CHECK(render::extract(s, desc, arena, list).layers == 1);
    REQUIRE(list.quads().size() == 2);
    CHECK(list.quads()[0].page == 1);
    CHECK(list.quads()[0].uv[0] == 4);
    CHECK(list.quads()[1].page == 3);
    CHECK(list.quads()[1].uv[0] == 9);
    REQUIRE_FALSE(picks.empty());
    CHECK(picks.front().quad.page == 1);
    sheets[6].clear();
    arena.reset();
    list.clear();
    CHECK(render::extract(s, desc, arena, list).skipped == 1);
    CHECK(list.quads().size() == 1);
    sprite.srcPos.x++;
    arena.reset();
    list.clear();
    CHECK(render::extract(s, desc, arena, list).skipped == 1);
    CHECK(list.quads().empty());
}

TEST_CASE("reveal uses the interpolated feet and both boundaries of a shared corner") {
    scene::Scene level;
    auto& reg = level.registry();
    const auto actor = level.spawn({8, 8, 0});
    const auto object = level.spawn({10, 10, 0});
    auto& sprite = reg.emplace<scene::Sprite>(object, scene::Sprite{.image = 0, .reveal = true});
    FrameArena arena;
    RenderList list;
    const std::vector<AtlasRegion> images{region(12, 24)};
    const auto marked = [&](float alpha = 1.f) {
        list.clear();
        arena.reset();
        const ExtractDesc d{.origin = {-80, -80},
                            .target = {200, 200},
                            .alpha = alpha,
                            .images = images,
                            .artPixelsPerUnit = 2};
        render::extract(level, d, arena, list);
        REQUIRE(list.quads().size() == 1u);
        return (list.quads()[0].flags & render::kFlagReveal) != 0;
    };
    CHECK_FALSE(marked());
    reg.emplace<fx::RevealFocus>(actor);
    CHECK(marked());
    level.teleport(actor, {12, 12, 0});
    auto& prev = reg.get<scene::PreviousTransform>(actor);
    prev.x = prev.y = 8;
    CHECK(marked(0));
    CHECK_FALSE(marked(.5f));
    CHECK_FALSE(marked());
    level.teleport(actor, {8, 12, 0});
    sprite.kind = scene::SpriteKind::EastFace;
    CHECK(marked());
    sprite.kind = scene::SpriteKind::SouthFace;
    CHECK_FALSE(marked());
    sprite.kind = scene::SpriteKind::Segment;
    reg.emplace<scene::SegmentProp>(object, scene::SegmentProp{.b = {16, 0}, .solid = false});
    CHECK_FALSE(marked());
    level.teleport(actor, {12, 8, 0});
    CHECK(marked());
    sprite.kind = scene::SpriteKind::Flat;
    CHECK(marked());
    reg.emplace<scene::RevealCorner>(object);
    for (const auto kind : {scene::SpriteKind::EastFace, scene::SpriteKind::SouthFace}) {
        sprite.kind = kind;
        for (glm::vec3 at :
             {glm::vec3(12, 8, 0), glm::vec3(8, 12, 0), glm::vec3(10, 9, 0), glm::vec3(9, 10, 0)}) {
            level.teleport(actor, at);
            CHECK_FALSE(marked());
        }
        level.teleport(actor, {9, 9, 0});
        CHECK(marked());
        reg.get<fx::RevealFocus>(actor).enabled = false;
        CHECK_FALSE(marked());
        reg.get<fx::RevealFocus>(actor).enabled = true;
    }
}
