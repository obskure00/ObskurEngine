#include "editor/geometry.hpp"
#include "rpg/ai/steering.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>

namespace {
using namespace obskur;
using namespace obskur::editor;
using Json = MapSession::Json;
constexpr auto town = "maps/town.tmj";

struct Room {
    assets::Vfs files;
    Geometry tool;
    MapSession session;
    MapDocument blank() {
        REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "games/sample"));
        auto root = Json::parse(*files.readText(town));
        root["layers"] = Json::array();
        return MapDocument::open(town, root.dump());
    }
    Room() : session(blank()) { refresh(); }
    void refresh() { REQUIRE(tool.refresh(session.document(), files)); }
    bool put(Brush brush, glm::ivec2 cell, glm::ivec2 size = {1, 1}, int replace = 0) {
        tool.brush = brush;
        tool.size = size;
        return tool.apply(session, files, 0, cell, replace);
    }
};

TEST_CASE("geometry workspace builds a raised room and routes a physics actor to a return warp") {
    Room room;
    auto& g = room.tool;
    REQUIRE(g.palette.at(24).find("stairsN") != std::string::npos);
    g.gid = 3;
    REQUIRE(room.put(Brush::Height, {2, 1}, {6, 4}));
    g.gid = 24;
    REQUIRE(room.put(Brush::Height, {4, 5}));
    g.gid = 8;
    REQUIRE(room.put(Brush::Ground, {2, 1}, {6, 4}));
    g.gid = 13;
    REQUIRE(room.put(Brush::SouthCliff, {3, 4}));
    g.gid = 17;
    REQUIRE(room.put(Brush::EastCliff, {7, 4}));
    g.name = "entry";
    REQUIRE(room.put(Brush::Spawn, {4, 8}));
    g.name = "return";
    g.targetMap = "town.tmj";
    g.targetSpawn = "entry";
    REQUIRE(room.put(Brush::Warp, {4, 2}));
    g.bottom = 16;
    g.top = 48;
    REQUIRE(room.put(Brush::BlockSouth, {4, 2}));
    room.refresh();
    g.from = {4, 8};
    g.to = {4, 2};
    g.path(0);
    REQUIRE(g.route);
    CHECK(g.grid.moveFloor({{4, 2}, 0}, 1) == -1);
    CHECK(g.preview->map.faceTile({3, 4}, true) != world::kNoTile);
    CHECK(g.preview->map.faceTile({7, 4}, false) != world::kNoTile);
    CHECK(g.preview->map.topTile({2, 1}) != world::kNoTile);
    CHECK(g.preview->map.shape({4, 5}) == world::CellShape::StairsN);
    CHECK(g.preview->map.level({4, 2}) == 1);
    CHECK(std::ranges::find(g.route->cells, rpg::NavCell{{4, 5}, 0}) != g.route->cells.end());
 // Independently reconstruct the game from the exported bytes.
    const auto loaded =
        world::parseTiledMap(*room.session.document().serialize(), town, [&](std::string_view rel) {
            return room.files.read(*room.session.document().resolve(rel));
        });
    REQUIRE(loaded);
    const auto style = scene::terrainStyleOf(*loaded);
    CHECK(style.stairs[0] != world::kNoTile);
    CHECK(style.ramp[0] != world::kNoTile);
    CHECK(style.ramp[3] != world::kNoTile);
    auto runtime = world::buildTileMap(*loaded);
    scene::Scene scene;
    scene.setMap(runtime.map);
    const auto inst = scene::instantiateMap(scene, *loaded, runtime.colliders, {});
    REQUIRE(inst.walls == 1);
    REQUIRE(inst.warps.size() == 1);
    const auto& warp = inst.warps.front();
    CHECK(warp.targetMap == town);
    REQUIRE(inst.spawn(warp.targetSpawn));
    rpg::addSteering(scene);
    const auto actor = scene.spawn(inst.spawn(warp.targetSpawn)->pos);
    auto& reg = scene.registry();
    reg.emplace<physics::Body>(actor);
    rpg::setPath(reg.emplace<rpg::NavMover>(actor), g.route->points);
    for (int i = 0; i < 600 && !reg.get<rpg::NavMover>(actor).arrived; ++i) scene.step(1.f / 60);
    const auto& t = reg.get<scene::Transform>(actor);
    CAPTURE(t.x);
    CAPTURE(t.y);
    CAPTURE(t.z);
    CHECK(reg.get<rpg::NavMover>(actor).arrived);
    CHECK(t.z == doctest::Approx(16));
    CHECK(scene::insideWarp(warp, {t.x, t.y, t.z}));
    g.from = {-1, 3};
    g.path(0);
    CHECK_FALSE(g.route);
}

TEST_CASE("geometry workspace edits spans, lights, zones and ramps through undoable commands") {
    Room room;
    auto& g = room.tool;
    g.gid = 20;
    REQUIRE(room.put(Brush::Height, {2, 3}));
    room.refresh();
    CHECK(g.preview->map.shape({2, 3}) == world::CellShape::RampN);
    g.gid = 0;
    REQUIRE(room.put(Brush::Height, {2, 3}));
    room.refresh();
    CHECK(g.preview->map.shape({2, 3}) == world::CellShape::Full);
    REQUIRE(room.session.undo());
    room.refresh();
    CHECK(g.preview->map.shape({2, 3}) == world::CellShape::RampN);
    REQUIRE(room.session.redo());
    REQUIRE(room.put(Brush::Collision, {3, 3}, {2, 2}));
    const int wall = room.session.selection().front();
    room.refresh();
    CHECK(g.preview->colliders.front().points.size() == 4);
    g.bottom = 7;
    g.top = 36;
    REQUIRE(room.put(Brush::BlockEast, {3, 3}, {1, 2}, wall));
    room.refresh();
    REQUIRE(g.preview->colliders.size() == 1);
    CHECK(g.preview->colliders.front().zBottom == 7);
    CHECK(g.preview->colliders.front().zTop == 36);
    CHECK(g.preview->colliders.front().points.size() == 2);
    CHECK(g.grid.moveFloor({{3, 3}, 0}, 0) == -1);
    g.exposure = -1;
    g.name = "shade";
    REQUIRE(room.put(Brush::Zone, {1, 1}, {2, 2}));
    g.radius = 77;
    g.intensity = 2;
    g.name = "torch";
    REQUIRE(room.put(Brush::Light, {4, 1}));
    auto loaded =
        world::parseTiledMap(*room.session.document().serialize(), town, [&](std::string_view rel) {
            return room.files.read(*room.session.document().resolve(rel));
        });
    REQUIRE(loaded);
    auto zones = scene::mapZones(*loaded, &room.files);
    REQUIRE(zones.size() == 1);
    CHECK(Json::parse(zones.front().environment).at("exposure") == -1);
    scene::Scene scene;
    scene.setMap(g.preview->map);
    auto inst = scene::instantiateMap(scene, *loaded, g.preview->colliders, {});
    REQUIRE(inst.entities.size() == 1);
    auto& light = scene.registry().get<scene::Light>(inst.entities.front());
    CHECK(light.radius == 77);
    CHECK(light.intensity == 2);
}

TEST_CASE("geometry workspace rejects invalid edits without touching selection or history") {
    Room room;
    auto& g = room.tool;
    g.name = "start";
    REQUIRE(room.put(Brush::Spawn, {1, 1}));
    const auto before = room.session.document().serialize();
    const auto selection = room.session.selection();
    CHECK_FALSE(room.put(Brush::Spawn, {2, 2}));
    CHECK_FALSE(room.put(Brush::Collision, {1, 1}, {1, 1}, selection.front()));
    g.bottom = g.top;
    CHECK_FALSE(room.put(Brush::BlockEast, {1, 1}));
    g.targetMap = "../../../other.tmj";
    g.targetSpawn = "start";
    CHECK_FALSE(room.put(Brush::Warp, {1, 2}));
    g.targetMap = "town.tmj";
    g.targetSpawn = "unknown";
    CHECK_FALSE(room.put(Brush::Warp, {1, 2}));
    g.radius = 0;
    CHECK_FALSE(room.put(Brush::Light, {2, 2}));
    g.gid = 500;
    CHECK_FALSE(room.put(Brush::Height, {1, 1}));
    g.gid = 1;
    CHECK_FALSE(room.put(Brush::Height, {9, 9}, {1, 2}));
    CHECK_FALSE(room.put(Brush::Height, {-1, 0}));
    CHECK_FALSE(room.put(Brush::Height, {2, 1}, {0, 3}));
    CHECK_FALSE(g.apply(room.session, room.files, 1, {1, 1}));
    CHECK(room.session.document().serialize() == before);
    CHECK(room.session.selection() == selection);
    REQUIRE(room.session.undo());
    CHECK_FALSE(room.session.dirty());
    assets::Vfs empty;
    CHECK_FALSE(g.refresh(room.session.document(), empty));
    CHECK_FALSE(g.preview);
    CHECK(g.palette.empty());
}
} // namespace

TEST_CASE("geometry workspace edits a warp across maps and preserves its ID") {
    Room room;
    auto& g = room.tool;
    g.name = "home";
    REQUIRE(room.put(Brush::Spawn, {0, 0}));
    g.targetMap = "town.tmj";
    g.targetSpawn = "home";
    REQUIRE(room.put(Brush::Warp, {1, 1}));
    int id = room.session.selection().front();
    g.targetMap = "crypt.tmj";
    g.targetSpawn = "start";
    REQUIRE(room.put(Brush::Warp, {2, 2}, {2, 1}, id));
    const auto* obj = room.session.document().object(id);
    REQUIRE(obj);
    CHECK(*WorldWorkspace::property(*obj, "targetMap") == "crypt.tmj");
    CHECK(*WorldWorkspace::property(*obj, "targetSpawn") == "start");
    CHECK(obj->at("width") == 32);
    auto tree = room.session.document().root();
    tree["layers"][0]["properties"] =
        Json::array({{{"name", "floor"}, {"type", "int"}, {"value", -1}}});
    CHECK_FALSE(g.refresh(MapDocument::open(town, tree.dump()), room.files));
}

TEST_CASE("geometry workspace converts the sample point warp into a rectangle without losing its "
          "transition") {
    Room room;
    MapSession edit(MapDocument::open(town, *room.files.readText(town)));
    auto& g = room.tool;
    REQUIRE(g.refresh(edit.document(), room.files));
    const auto* before = edit.document().object(7);
    REQUIRE(before);
    REQUIRE(before->at("point") == true);
    const auto transition = *WorldWorkspace::property(*before, "transition");
    g.brush = Brush::Warp;
    g.name = "crypt door";
    g.targetMap = "crypt.tmj";
    g.targetSpawn = "start";
    g.size = {2, 2};
    REQUIRE(g.apply(edit, room.files, 0, {4, 5}, 7));
    const auto* after = edit.document().object(7);
    REQUIRE(after);
    CHECK_FALSE(after->contains("point"));
    CHECK(after->at("width") == 32);
    CHECK(*WorldWorkspace::property(*after, "transition") == transition);
}

TEST_CASE(
    "terrain transitions: Height repaint and undo preserve Ground across a document round trip") {
    using namespace obskur;
    using namespace obskur::editor;
    assets::Vfs files;
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/meadow"));
    const auto text = files.readText("meadow.tmj");
    REQUIRE(text);
    MapSession session(MapDocument::open("meadow.tmj", *text));
    Geometry paint;
    REQUIRE(paint.refresh(session.document(), files));
    paint.brush = Brush::Height;
    paint.gid = 2;
    REQUIRE(paint.apply(session, files, 0, {32, 32}));
    auto check = [&](int terrain) {
        const auto bytes = session.document().serialize();
        REQUIRE(bytes);
        auto reopened = MapDocument::open("meadow.tmj", *bytes);
        Geometry view;
        REQUIRE(view.refresh(reopened, files));
        CHECK(view.preview->map.terrain({32, 32}) == terrain);
        CHECK(view.preview->map.topTile({32, 32}) == world::kNoTile);
        CHECK(view.preview->map.topTile({33, 32}) == 2);
    };
    check(1);
    REQUIRE(session.undo());
    check(0);
    REQUIRE(session.redo());
    check(1);
}
