// Map travel (roadmap M13.5): warps, spawn placement, map metadata, the clock across maps and
// fast-travel locations, on the warp_a / warp_b fixtures.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "rpg/ai/enemies.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/party/party.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <vector>

namespace {

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";

glm::vec3 positionOf(obskur::Engine& engine, entt::entity e) {
    const auto& t = engine.scene().registry().get<obskur::scene::Transform>(e);
    return {t.x, t.y, t.z};
}

entt::entity findNamed(obskur::Engine& engine, std::string_view name) {
    for (const auto [e, n] : engine.scene().registry().view<obskur::scene::Name>().each()) {
        if (n.name == name) return e;
    }
    return entt::null;
}

void settle(obskur::Engine& engine) {
    for (int i = 0; i < 120 && engine.transitioning(); ++i) REQUIRE(engine.step(1));
    REQUIRE_FALSE(engine.transitioning());
}

} // namespace

TEST_CASE("Travel: a warp there and back keeps the chest open and the clock running") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    CHECK(engine->mapInfo().displayName == "map.yard");
    CHECK_FALSE(engine->mapInfo().indoor);
    REQUIRE(engine->mapInstance().warps.size() == 1);
    CHECK(engine->mapInstance().warps[0].targetMap == "tiled/warp_b.tmj");

    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn();
    reg.emplace<obskur::physics::Body>(hero);
    reg.emplace<scene::PlayerControl>(hero);
    const entt::entity pet = engine->scene().spawn({-40.0f, -40.0f, 0.0f});
    rpg::Follower follow;
    follow.leader = hero;
    reg.emplace<rpg::Follower>(pet, follow);
    REQUIRE(engine->placeAtSpawn(hero, "start"));

    scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 6.0f;
    env.dayMinutes = 1.0f; // 24 hours a minute: an hour every 2.5 seconds
    env.rain = 0.5f;
    REQUIRE(engine->step(2));
    // Standing at the start discovers its location.
    const auto locations = engine->discoveredLocations();
    REQUIRE(locations.size() == 1);
    CHECK(locations[0].map == "tiled/warp_a.tmj");
    CHECK(locations[0].spawn == "start");
    CHECK(locations[0].name == "loc.yard");

    // The chest is opened (a persistent field change).
    const entt::entity chest = findNamed(*engine, "chest");
    REQUIRE(chest != entt::null);
    REQUIRE(engine->world().setPersistentField(reg, chest, "Body", "height",
                                               scene::FieldValue::ofNumber(2.0)));
    const float hourBefore = env.timeOfDay;

    // Walking into the warp fades out to the cellar.
    engine->scene().teleport(hero, {72.0f, 24.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK(engine->transitioning());
    settle(*engine);
    REQUIRE(engine->tiledMap() != nullptr);
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");
    CHECK(engine->mapInfo().displayName == "map.cellar");
    CHECK(engine->mapInfo().indoor);
    const glm::vec3 arrived = positionOf(*engine, hero);
    CHECK(arrived.x == doctest::Approx(24.0f));
    CHECK(arrived.y == doctest::Approx(24.0f));
    CHECK(glm::distance(positionOf(*engine, pet), arrived) < 16.0f); // the follower came along
    CHECK(env.music == "music/cellar.ogg");
    CHECK(env.rain == 0.0f); // no rain indoors
    CHECK(env.timeOfDay > hourBefore); // the clock ran on through the transition
    CHECK(engine->lastTravelMs() > 0.0);
    CHECK(engine->lastTravelMs() < 500.0); // §19
    MESSAGE("travel took " << engine->lastTravelMs() << " ms");

    // Standing still on arrival does not warp again.
    REQUIRE(engine->step(10));
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");

    // Back through the cellar's warp, which has no transition: the map changes at once.
    const float hourInCellar = env.timeOfDay;
    engine->scene().teleport(hero, {8.0f, 56.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->transitioning());
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    CHECK(positionOf(*engine, hero).x == doctest::Approx(40.0f));
    CHECK(positionOf(*engine, hero).y == doctest::Approx(72.0f));
    const entt::entity again = findNamed(*engine, "chest");
    REQUIRE(again != entt::null);
    CHECK(reg.get<obskur::physics::Body>(again).height == doctest::Approx(2.0f)); // still open
    CHECK(env.music.empty());    // the cellar's music stays in the cellar
    CHECK(env.rain == 0.5f);     // the weather is back outside
    CHECK(env.timeOfDay >= hourInCellar);
    CHECK(engine->world().hour().has_value());

    // Fast travel to the discovered location.
    REQUIRE(engine->fastTravel(engine->discoveredLocations()[0]));
    settle(*engine);
    CHECK(positionOf(*engine, hero).x == doctest::Approx(24.0f));
    CHECK(positionOf(*engine, hero).y == doctest::Approx(24.0f));
}

TEST_CASE("Travel: a missing map is refused and the current map stays") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    CHECK_FALSE(engine->travel("tiled/nowhere.tmj", "start"));
    CHECK_FALSE(engine->travel("tiled/nowhere.tmj", "start", std::nullopt));
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    CHECK_FALSE(engine->transitioning());
}

TEST_CASE("Travel: a companion from the map joins the party and comes along (M13.6)") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn();
    reg.emplace<obskur::physics::Body>(hero);
    REQUIRE(engine->placeAtSpawn(hero, "start"));
    const entt::entity mate = findNamed(*engine, "chest"); // a map object that joins
    REQUIRE(mate != entt::null);
    rpg::Party party(engine->scene());
    REQUIRE(party.join(hero));
    REQUIRE(party.join(mate));
    CHECK(engine->players() == std::vector<entt::entity>{hero});

    REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a", std::nullopt));
    REQUIRE(reg.valid(mate)); // kept, not destroyed with the map
    CHECK(glm::distance(positionOf(*engine, mate), positionOf(*engine, hero)) < 16.0f);
    CHECK_FALSE(reg.all_of<scene::PersistentId>(mate));

    // Back on its old map it is not there twice.
    REQUIRE(engine->travel("tiled/warp_a.tmj", "start", std::nullopt));
    REQUIRE(reg.valid(mate));
    int chests = 0;
    for (const auto [e, n] : reg.view<scene::Name>().each()) chests += n.name == "chest" ? 1 : 0;
    CHECK(chests == 1);
    CHECK(party.members().size() == 2);
}

TEST_CASE("golden: the minimap (M13.7)") {
    using namespace obskur;
    auto engine = test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                          .window = {480, 270},
                                          .resolution = {240, 135},
                                          .scaleMode = ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/two_level.tmj"));
    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn({40.0f, 104.0f, 0.0f});
    reg.emplace<scene::PlayerControl>(hero);
    const entt::entity mate = engine->scene().spawn({24.0f, 120.0f, 0.0f});
    reg.emplace<rpg::PartyMember>(mate);
    const entt::entity grunt = engine->scene().spawn({88.0f, 104.0f, 0.0f});
    reg.emplace<rpg::Enemy>(grunt);
    const entt::entity far = engine->scene().spawn({2000.0f, 2000.0f, 0.0f});
    reg.emplace<rpg::Enemy>(far); // out of range and off the map: not shown

    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastMinimap().drawn); // off by default
    MinimapDesc desc;
    desc.enabled = true;
    engine->setMinimap(desc);
    REQUIRE(engine->step(1));
    const MinimapReport& r = engine->lastMinimap();
    REQUIRE(r.drawn);
    CHECK(r.rect.right() == 240 - desc.margin.x);
    CHECK(r.rect.pos.y == desc.margin.y);
    CHECK(r.markers.size() == 3); // the enemy in range, the companion, the player
    // The player is the centre of the picture.
    CHECK(r.markers.back() == r.rect.pos + glm::ivec2(1) + desc.size / 2);
    const auto golden =
        test::checkGolden("minimap", engine->lastUi(), 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
