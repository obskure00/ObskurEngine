// The physics debug draw (§17 Physics panel; roadmap M3.8): the scene's shapes with their
// heights, as world-space lines and labels.

#include "core/projection.hpp"
#include "render/physics_debug.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using Shape = physics::PhysicsWorld::DebugShape;

namespace {

std::size_t countKind(const std::vector<Shape>& shapes, Shape::Kind kind) {
    return static_cast<std::size_t>(std::count_if(
        shapes.begin(), shapes.end(), [kind](const Shape& s) { return s.kind == kind; }));
}

} // namespace

TEST_CASE("the debug shapes carry spans, extents and trigger states") {
    scene::Scene s;
    world::TileMap map({.size = {8, 8}});
    map.fillLevel({4, 0}, {4, 8}, 1); // a cliff along x = 64
    s.setMap(map);
    const auto hero = s.spawn({32.0f, 32.0f, 0.0f});
    s.registry().emplace<physics::Body>(hero, physics::Body{.radius = 4.0f, .height = 24.0f});
    const auto plate = s.spawn({32.0f, 32.0f, 0.0f});
    s.registry().emplace<physics::Trigger>(plate, physics::Trigger{.bottom = 0.0f, .top = 4.0f});
    const auto far = s.spawn({100.0f, 100.0f, 16.0f});
    s.registry().emplace<physics::Trigger>(far, physics::Trigger{.bottom = 0.0f, .top = 8.0f});
    s.step(1.0f / 60.0f);

    std::vector<Shape> shapes;
    s.physicsDebugShapes({-1.0f, -1.0f}, {129.0f, 129.0f}, shapes);
    CHECK(countKind(shapes, Shape::Kind::Wall) == s.physics().wallShapeCount());
    REQUIRE(countKind(shapes, Shape::Kind::Body) == 1);
    REQUIRE(countKind(shapes, Shape::Kind::Sensor) == 2);
    for (const Shape& d : shapes) {
        if (d.kind == Shape::Kind::Body) {
            CHECK(d.entity == static_cast<std::uint32_t>(entt::to_integral(hero)));
            CHECK(d.footprint == physics::FootprintShape::Circle);
            CHECK(d.radius == 4.0f);
            CHECK(d.bottom == 0.0f);
            CHECK(d.top == 24.0f);
        } else if (d.kind == Shape::Kind::Sensor) {
            const bool isPlate = d.entity == static_cast<std::uint32_t>(entt::to_integral(plate));
            CHECK(d.footprint == physics::FootprintShape::Box);
            CHECK(d.halfExtents == glm::vec2{8.0f, 8.0f});
            CHECK(d.bottom == (isPlate ? 0.0f : 16.0f));
            CHECK(d.top == (isPlate ? 4.0f : 24.0f));
            CHECK(d.active == isPlate); // the hero stands on the plate
        }
    }
    // The cliff face: a ledge wall over [0, 16) along x = 64.
    const bool cliff = std::any_of(shapes.begin(), shapes.end(), [](const Shape& d) {
        return d.kind == Shape::Kind::Wall && d.a.x == 64.0f && d.b.x == 64.0f &&
               d.bottom == 0.0f && d.top == 16.0f && d.ledge;
    });
    CHECK(cliff);

    // A box around the hero alone finds it, its plate and the walls nearby, not the far trigger.
    std::vector<Shape> near;
    s.physicsDebugShapes({20.0f, 20.0f}, {44.0f, 44.0f}, near);
    CHECK(countKind(near, Shape::Kind::Body) == 1);
    CHECK(countKind(near, Shape::Kind::Sensor) == 1);
}

TEST_CASE("the debug draw outlines every shape from its bottom to its top") {
    std::vector<Shape> shapes;
    shapes.push_back({.kind = Shape::Kind::Wall,
                      .a = {64.0f, 0.0f},
                      .b = {64.0f, 32.0f},
                      .bottom = 0.0f,
                      .top = 16.0f,
                      .ledge = true});
    shapes.push_back({.kind = Shape::Kind::Wall,
                      .a = {0.0f, 0.0f},
                      .b = {128.0f, 0.0f},
                      .bottom = -1e6f,
                      .top = 1e6f}); // the map boundary
    shapes.push_back({.kind = Shape::Kind::Body,
                      .centre = {32.0f, 32.0f},
                      .radius = 4.0f,
                      .bottom = 16.0f,
                      .top = 40.0f});
    shapes.push_back({.kind = Shape::Kind::Sensor,
                      .centre = {48.0f, 48.0f},
                      .footprint = physics::FootprintShape::Box,
                      .halfExtents = {8.0f, 8.0f},
                      .bottom = 0.0f,
                      .top = 4.0f,
                      .active = true});
    render::PhysicsDebugDraw draw;
    render::buildPhysicsDebugDraw(shapes, {-64.0f, 512.0f}, draw);
    // Walls: 4 lines each; the circle: 16 + 16 edges and 2 verticals; the box: 4 + 4 + 4.
    CHECK(draw.lines.size() == 4 + 4 + 34 + 12);
    REQUIRE(draw.labels.size() == 4);
    CHECK(draw.labels[0].text == "z 0..16");
    CHECK(draw.labels[0].colour == render::DebugColour::Ledge);
    CHECK(draw.labels[1].text == "z all");
    CHECK(draw.labels[1].colour == render::DebugColour::Boundary);
    CHECK(draw.labels[2].text == "z 16..40");
    CHECK(draw.labels[3].colour == render::DebugColour::TriggerActive);
    // The ledge wall's verticals run from z 0 to 16; the body's rings sit at z 16 and 40.
    CHECK(draw.lines[2].a == glm::vec3{64.0f, 0.0f, 0.0f});
    CHECK(draw.lines[2].b == glm::vec3{64.0f, 0.0f, 16.0f});
    for (std::size_t i = 8; i < 8 + 32; ++i) {
        const float z = draw.lines[i].a.z;
        CHECK((z == 16.0f || z == 40.0f));
    }
    // Over the wall limit, walls go unlabelled.
    render::PhysicsDebugDraw quiet;
    render::buildPhysicsDebugDraw(shapes, {-64.0f, 512.0f}, quiet, 1);
    CHECK(quiet.labels.size() == 2);
}

TEST_CASE("the view's world bounds hold every point the view can show") {
    const glm::ivec2 origin{-120, 40}, size{242, 137};
    const glm::vec2 zRange{-64.0f, 512.0f};
    glm::vec2 lo, hi;
    render::viewWorldBounds(origin, size, zRange, lo, hi);
    for (const float z : {zRange.x, 0.0f, 100.0f, zRange.y}) {
        for (const glm::vec2 corner :
             {glm::vec2(origin), glm::vec2(origin + glm::ivec2(size.x, 0)),
              glm::vec2(origin + glm::ivec2(0, size.y)), glm::vec2(origin + size)}) {
            // The point on that pixel at height z: x − y = d, (x + y)/2 − z = s.
            const float sum = 2.0f * (corner.y + z);
            const glm::vec2 xy{(sum + corner.x) * 0.5f, (sum - corner.x) * 0.5f};
            CHECK(xy.x >= lo.x - 1e-3f);
            CHECK(xy.y >= lo.y - 1e-3f);
            CHECK(xy.x <= hi.x + 1e-3f);
            CHECK(xy.y <= hi.y + 1e-3f);
            CHECK(project({xy, z}).x == doctest::Approx(corner.x));
        }
    }
}
