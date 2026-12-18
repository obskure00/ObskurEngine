// Lights (roadmap M5.4, ARCHITECTURE.md §9.7): flicker and Tiled `Lights` layers.

#include "sim/scene/light.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>

#include <cmath>

using obskur::scene::Light;
using obskur::scene::LightKind;

TEST_CASE("lights: flicker stays in range, varies smoothly and repeats exactly") {
    Light steady;
    CHECK(obskur::scene::flickerScale(steady, 7, 1.25) == 1.0f);
    Light torch;
    torch.flicker = 0.4f;
    torch.flickerHz = 8.0f;
    float lo = 1.0f, hi = 0.0f, biggestStep = 0.0f;
    float last = obskur::scene::flickerScale(torch, 7, 0.0);
    for (int step = 1; step < 600; ++step) {
        const float s = obskur::scene::flickerScale(torch, 7, step / 60.0);
        CHECK(s >= 0.6f);
        CHECK(s <= 1.0f);
        lo = std::min(lo, s);
        hi = std::max(hi, s);
        biggestStep = std::max(biggestStep, std::abs(s - last));
        last = s;
    }
    CHECK(hi - lo > 0.2f);        // it does flicker
    CHECK(biggestStep < 0.15f);   // smoothly, at 60 steps per second
    CHECK(obskur::scene::flickerScale(torch, 7, 2.5) == obskur::scene::flickerScale(torch, 7, 2.5));
    CHECK(obskur::scene::flickerScale(torch, 7, 2.5) != obskur::scene::flickerScale(torch, 8, 2.5));
}

TEST_CASE("Tiled: Lights objects spawn lights from their properties, above the ground") {
    namespace world = obskur::world;
    world::TiledMap m;
    m.path = "tiled/lights.tmj";
    m.size = {4, 4};
    const auto prop = [](std::string name, std::string type, std::string text, double number) {
        world::Property p;
        p.name = std::move(name);
        p.type = std::move(type);
        p.text = std::move(text);
        p.number = number;
        return p;
    };
    world::MapObject torch;
    torch.id = 3;
    torch.layerClass = "Lights";
    torch.shape = world::ShapeKind::Point;
    torch.pos = {24.0f, 40.0f, 0.0f};
    torch.properties = {prop("radius", "int", "", 48), prop("color", "color", "#ffff8040", 0),
                        prop("falloff", "float", "", 2.5), prop("flicker", "float", "", 0.3),
                        prop("height", "int", "", 20)};
    m.objects.push_back(torch);
    world::MapObject spot;
    spot.id = 4;
    spot.layerClass = "Lights";
    spot.shape = world::ShapeKind::Point;
    spot.pos = {8.0f, 8.0f, 30.0f};
    spot.hasZ = true;
    spot.properties = {prop("kind", "string", "Spot", 0),
                       prop("Light.coneDegrees", "float", "", 20)};
    m.objects.push_back(spot);

    obskur::scene::Scene scene;
    world::TileMap ground({.size = {4, 4}});
    ground.fillLevel({1, 2}, {1, 1}, 1); // the torch stands on a level-1 cell (16 high)
    scene.setMap(ground);
    const obskur::scene::MapInstance inst = obskur::scene::instantiateMap(scene, m, {}, {});
    REQUIRE(inst.entities.size() == 2);
    auto& reg = scene.registry();
    const Light& a = reg.get<Light>(inst.entities[0]);
    CHECK(a.kind == LightKind::Point);
    CHECK(a.radius == 48.0f);
    CHECK(a.falloff == 2.5f);
    CHECK(a.color == glm::u8vec4(255, 128, 64, 255));
    CHECK(a.flicker == doctest::Approx(0.3f));
    const auto& t = reg.get<obskur::scene::Transform>(inst.entities[0]);
    CHECK(t.z == 36.0f); // 16 ground + 20
    const Light& b = reg.get<Light>(inst.entities[1]);
    CHECK(b.kind == LightKind::Spot);
    CHECK(b.coneDegrees == 20.0f);
    CHECK(reg.get<obskur::scene::Transform>(inst.entities[1]).z == 30.0f);
    CHECK(reg.get<obskur::scene::PersistentId>(inst.entities[1]).object == 4);
}

TEST_CASE("Emitter slices: light data from a slice's user data") {
    using obskur::scene::parseEmitterLight;
    const auto torch = parseEmitterLight("color=#ffb050 radius=40 intensity=1.5 flicker=0.25");
    REQUIRE(torch.has_value());
    CHECK(torch->light.color == glm::u8vec4(255, 176, 80, 255));
    CHECK(torch->light.radius == 40.0f);
    CHECK(torch->light.intensity == 1.5f);
    CHECK(torch->light.flicker == 0.25f);
    CHECK_FALSE(torch->height.has_value());

    const auto empty = parseEmitterLight("  ");
    REQUIRE(empty.has_value()); // the Light defaults
    CHECK(empty->light.radius == Light{}.radius);
    CHECK(empty->light.falloff == 8.f);
    CHECK_FALSE(empty->light.shadows);
    const auto broad = parseEmitterLight("falloff=0 shadows=1");
    REQUIRE(broad);
    CHECK(broad->light.shadows);
    CHECK(broad->light.falloff == 0.f);
    const auto narrow = parseEmitterLight("shadows=0 falloff=64");
    REQUIRE(narrow);
    CHECK_FALSE(narrow->light.shadows);
    CHECK(narrow->light.falloff == 64.f);
    for (auto invalid :
         {"falloff=-1", "falloff=65", "falloff=nan", "shadows=0.5", "shadows=2", "shadows=yes"})
        CHECK_FALSE(parseEmitterLight(invalid));

    const auto high = parseEmitterLight("height=12 flickerHz=3 color=#10203040");
    REQUIRE(high.has_value());
    CHECK(high->height == 12.0f);
    CHECK(high->light.flickerHz == 3.0f);
    CHECK(high->light.color == glm::u8vec4(16, 32, 48, 64));

    CHECK_FALSE(parseEmitterLight("radius").has_value());
    CHECK_FALSE(parseEmitterLight("radius=big").has_value());
    CHECK_FALSE(parseEmitterLight("glow=1").has_value());
    CHECK_FALSE(parseEmitterLight("color=#fff").has_value());
    CHECK_FALSE(parseEmitterLight("color=#gg0000").has_value());
}
