// Zones (roadmap M8.8, ARCHITECTURE.md §10.5): environment blending by priority and fade, and
// Tiled `Zones` layers.

#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/zones.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>

#include <cmath>

using obskur::scene::Environment;
using obskur::scene::Zone;

namespace {

Zone square(float x0, float y0, float size, float fade, int priority, std::string env) {
    Zone z;
    z.polygon = {{x0, y0}, {x0 + size, y0}, {x0 + size, y0 + size}, {x0, y0 + size}};
    z.fade = fade;
    z.priority = priority;
    z.environment = std::move(env);
    return z;
}

} // namespace

TEST_CASE("zones: blending mixes numbers, integers, colours, flags and names") {
    Environment a;
    a.ambient = 0.2f;
    a.lightBands = 2;
    a.fogColor = {0, 0, 0};
    a.lit = false;
    a.gradeLutB = "";
    a.cycle = {obskur::scene::TimeKey{}};
    Environment b = a;
    b.ambient = 0.6f;
    b.lightBands = 6;
    b.fogColor = {255, 255, 255};
    b.lit = true;
    b.gradeLutB = "luts/cave.png";
    b.cycle.clear();

    CHECK(obskur::scene::blendEnvironment(a, b, 0.0f) == a);
    const Environment half = obskur::scene::blendEnvironment(a, b, 0.5f);
    CHECK(half.ambient == doctest::Approx(0.4f));
    CHECK(half.lightBands == 4);
    CHECK(half.fogColor.r == 188); // linear-light mix: 0.5 in linear is 188 in sRGB
    CHECK(half.lit);
    CHECK(half.gradeLutB == "luts/cave.png");
    CHECK(half.cycle.size() == 1); // the base keeps its clock
    const Environment some = obskur::scene::blendEnvironment(a, b, 0.1f);
    CHECK_FALSE(some.lit);
    CHECK(some.gradeLutB == "luts/cave.png"); // names switch as soon as b has weight
    const Environment full = obskur::scene::blendEnvironment(a, b, 1.0f);
    CHECK(full.ambient == b.ambient);
    CHECK(full.cycle.size() == 1);
}

TEST_CASE("zones: the weight rises smoothly over the fade distance inside the edge") {
    const Zone z = square(0.0f, 0.0f, 100.0f, 20.0f, 0, "{}");
    CHECK(obskur::scene::zoneWeight(z, {-1.0f, 50.0f}) == 0.0f);
    CHECK(obskur::scene::zoneWeight(z, {0.5f, 50.0f}) < 0.01f);
    CHECK(obskur::scene::zoneWeight(z, {10.0f, 50.0f}) == doctest::Approx(0.5f));
    CHECK(obskur::scene::zoneWeight(z, {30.0f, 50.0f}) == 1.0f);
    // Monotonic and without jumps from the edge inward.
    float last = 0.0f;
    for (int i = 0; i <= 40; ++i) {
        const float w = obskur::scene::zoneWeight(z, {float(i) * 0.5f, 50.0f});
        CHECK(w >= last);
        CHECK(w - last < 0.06f);
        last = w;
    }
    const Zone hard = square(0.0f, 0.0f, 100.0f, 0.0f, 0, "{}");
    CHECK(obskur::scene::zoneWeight(hard, {0.5f, 50.0f}) == 1.0f);
}

TEST_CASE("zones: overlapping zones apply in priority order") {
    Environment base;
    base.ambient = 0.5f;
    const Zone low = square(0.0f, 0.0f, 100.0f, 0.0f, 0, R"({"ambient": 0.1})");
    const Zone high = square(50.0f, 0.0f, 100.0f, 0.0f, 5, R"({"ambient": 0.9})");
    // The high-priority zone wins where both cover, whatever the order they are listed in.
    const Zone both[] = {high, low};
    CHECK(obskur::scene::zonedEnvironment(base, both, {75.0f, 50.0f}).ambient == 0.9f);
    CHECK(obskur::scene::zonedEnvironment(base, both, {25.0f, 50.0f}).ambient == 0.1f);
    CHECK(obskur::scene::zonedEnvironment(base, both, {200.0f, 50.0f}).ambient == 0.5f);
    // Overrides only touch what they name.
    CHECK(obskur::scene::zonedEnvironment(base, both, {75.0f, 50.0f}).fogDensity ==
          base.fogDensity);
}

TEST_CASE("zones: the scene blends them in at the followed entity's foot") {
    obskur::scene::Scene scene;
    scene.environment().ambient = 0.5f;
    CHECK(&scene.zonedEnvironment() == &scene.environment()); // no zones: the base
    scene.setZones({square(0.0f, 0.0f, 100.0f, 40.0f, 0, R"({"ambient": 0.1})")});
    const entt::entity hero = scene.spawn({-20.0f, 50.0f, 0.0f});
    scene.follow(hero);
    scene.step(1.0f / 60.0f);
    CHECK(scene.zonedEnvironment().ambient == 0.5f);
    // Walking in, the ambient falls smoothly toward the zone's.
    float last = 0.5f;
    for (int i = 0; i < 60; ++i) {
        scene.registry().get<obskur::scene::Transform>(hero).x = float(i);
        scene.step(1.0f / 60.0f);
        const float a = scene.zonedEnvironment().ambient;
        CHECK(a <= last);
        CHECK(last - a < 0.03f);
        last = a;
    }
    CHECK(last == doctest::Approx(0.1f));
    CHECK(scene.environment().ambient == 0.5f); // the base is untouched
}

TEST_CASE("Tiled: Zones objects become zones with their overrides") {
    namespace world = obskur::world;
    world::TiledMap m;
    m.path = "tiled/zones.tmj";
    m.size = {8, 8};
    const auto prop = [](std::string name, std::string type, std::string text, double number) {
        world::Property p;
        p.name = std::move(name);
        p.type = std::move(type);
        p.text = std::move(text);
        p.number = number;
        return p;
    };
    world::MapObject cave;
    cave.id = 7;
    cave.name = "cave";
    cave.layerClass = "Zones";
    cave.shape = world::ShapeKind::Rectangle;
    cave.pos = {16.0f, 32.0f, 0.0f};
    cave.size = {64.0f, 48.0f};
    cave.properties = {prop("priority", "int", "", 2), prop("fade", "float", "", 12),
                       prop("ambient", "float", "", 0.15),
                       prop("fogColor", "color", "#ff102030", 0), prop("lightBands", "int", "", 3)};
    m.objects.push_back(cave);
    world::MapObject bad;
    bad.id = 8;
    bad.layerClass = "Zones";
    bad.shape = world::ShapeKind::Polygon;
    bad.points = {{0.0f, 0.0f}, {10.0f, 0.0f}, {0.0f, 10.0f}};
    bad.properties = {prop("notAField", "float", "", 1)};
    m.objects.push_back(bad);

    const std::vector<Zone> zones = obskur::scene::mapZones(m, nullptr);
    REQUIRE(zones.size() == 1); // the zone with an unknown field is left out
    const Zone& z = zones[0];
    CHECK(z.name == "cave");
    CHECK(z.priority == 2);
    CHECK(z.fade == 12.0f);
    REQUIRE(z.polygon.size() == 4);
    CHECK(z.polygon[2] == glm::vec2(80.0f, 80.0f));
    const Environment inside = obskur::scene::zonedEnvironment({}, zones, {48.0f, 56.0f});
    CHECK(inside.ambient == doctest::Approx(0.15f));
    CHECK(inside.fogColor == glm::u8vec3(0x10, 0x20, 0x30));
    CHECK(inside.lightBands == 3);
}
