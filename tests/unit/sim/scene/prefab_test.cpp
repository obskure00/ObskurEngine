#include "sim/scene/prefab.hpp"

#include "sim/anim/animator.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>

using namespace obskur;
using namespace obskur::scene;

namespace {
const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";
} // namespace

TEST_CASE("Prefab: parses components and their field values") {
    const auto prefab = parsePrefab(R"({"components": {
        "Sprite": {"pivot": [16, 30], "kind": "Flat", "tint": "#80ff0000"},
        "Body": {"radius": 5, "ledge": "Block", "dynamic": false}}})",
                                    "prefabs/a.json");
    REQUIRE(prefab);
    REQUIRE(prefab->components.size() == 2);
    CHECK(prefab->components[0].base == "prefabs/a.json");
    std::string error;
    CHECK_FALSE(
        parsePrefab(R"({"components": {"Sprite": {"pivot": [1, "x"]}}})", "b.json", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(parsePrefab("[1, 2]", "c.json"));
}

TEST_CASE("Prefab: instantiation fills reflected components, enums, colours and overrides") {
    Scene scene;
    const auto prefab = parsePrefab(R"({"components": {
        "Sprite": {"pivot": [16, 30], "kind": "Flat", "tint": "#80ff0000", "depthBias": 2.5},
        "Body": {"radius": 5, "height": 20, "ledge": "Block"},
        "PlayerControl": {"facing": "East"},
        "PendingNope": {},
        "Transform": {"x": 99}}})",
                                    "a.json");
    REQUIRE(prefab);
    PrefabComponent over;
    over.type = "Body";
    over.fields.push_back({"radius", FieldValue::ofNumber(6.0)});
    over.fields.push_back({"nope", FieldValue::ofNumber(1.0)});
    const PrefabComponent overrides[] = {over};
    const entt::entity e = instantiate(scene, *prefab, {10.0f, 20.0f, 0.0f}, {}, overrides);
    auto& reg = scene.registry();
    const auto& t = reg.get<Transform>(e);
    CHECK(t.x == 10.0f); // the prefab's Transform is ignored
    const auto& s = reg.get<Sprite>(e);
    CHECK(s.pivot == glm::ivec2(16, 30));
    CHECK(s.kind == SpriteKind::Flat);
    CHECK(s.tint == glm::u8vec4(255, 0, 0, 128));
    CHECK(s.depthBias == 2.5f);
    const auto& b = reg.get<physics::Body>(e);
    CHECK(b.radius == 6.0f); // overridden before the body was built
    CHECK(b.height == 20.0f);
    CHECK(b.ledge == physics::LedgePolicy::Block);
    CHECK(b.handle != 0);
    CHECK(reg.get<PlayerControl>(e).facing == Facing::East);
}

TEST_CASE("Prefab: string asset fields load relative to the prefab") {
    Scene scene;
    assets::AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const auto prefab = parsePrefab(R"({"components": {
        "Sprite": {"pivot": [16, 30]},
        "Animator": {"sheet": "../aseprite/hero.json", "clip": "walk", "direction": "E"}}})",
                                    "prefabs/hero.json");
    REQUIRE(prefab);
    std::vector<assets::AnyHandle> keep;
    const entt::entity e = instantiate(scene, *prefab, {}, {&assets, &keep});
    REQUIRE(keep.size() == 1);
    assets.waitAll();
    const auto& a = scene.registry().get<anim::Animator>(e);
    CHECK(a.sheet == keep[0].id());
    CHECK(a.clip == "walk");
    CHECK(a.direction == anim::Direction::E);
    CHECK(assets.path(a.sheet) == "aseprite/hero.json");
    CHECK(assets.state(a.sheet) == assets::AssetState::Ready);
}

TEST_CASE("Prefab: without a keep list the entity holds its assets until it is destroyed") {
    assets::AssetManager assets({.workers = 0}); // outlives the scene and its handles
    REQUIRE(assets.vfs().mount(kFixtures));
    Scene scene;
    const auto prefab = parsePrefab(R"({"components": {
        "Animator": {"sheet": "../aseprite/hero.json", "clip": "walk"}}})",
                                    "prefabs/hero.json");
    REQUIRE(prefab);
    const entt::entity e = instantiate(scene, *prefab, {}, {&assets, nullptr});
    assets.waitAll();
    const assets::AssetId sheet = scene.registry().get<anim::Animator>(e).sheet;
    REQUIRE(scene.registry().all_of<AssetRefs>(e));
    CHECK(assets.state(sheet) == assets::AssetState::Ready); // still referenced
    scene.registry().destroy(e);
    CHECK(assets.path(sheet).empty()); // released with the entity
}
