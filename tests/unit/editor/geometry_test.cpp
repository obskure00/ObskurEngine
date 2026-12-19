#include "editor/geometry.hpp"
#include "rpg/ai/steering.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <glm/geometric.hpp>
#include <tuple>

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

namespace {
struct Meadow {
    assets::Vfs files;
    Geometry g;
    MapDocument blank() {
        REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/meadow"));
        Json root = Json::parse(*files.readText("details.tmj"));
        auto& layers = root.at("layers");
        while (layers.size() > 2) layers.erase(layers.end() - 1);
        return MapDocument::open("details.tmj", root.dump());
    }
    MapSession session{blank()};
    Meadow() {
        REQUIRE(g.refresh(session.document(), files));
        g.biome = {"Garden", "flowers.tsj", 4, 0};
    }
    bool paint(Brush b, int tile, glm::ivec2 at, glm::ivec2 extent = {1, 1}) {
        g.brush = b;
        g.gid = tile;
        g.size = extent;
        if (!g.apply(session, files, 0, at)) return false;
        REQUIRE(g.refresh(session.document(), files));
        return true;
    }
    auto placements() {
        const auto& doc = session.document();
        const auto loaded =
            world::parseTiledMap(*doc.serialize(), doc.path(), [&](std::string_view file) {
                return files.read(*doc.resolve(file));
            });
        REQUIRE(loaded);
        auto style = scene::terrainStyleOf(*loaded);
        const auto map = world::buildTileMap(*loaded).map;
        std::vector<world::TerrainQuad> result;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) {
                auto chunk = world::buildChunkGeometry(map, {x, y}, style);
                result.insert(result.end(), chunk.quads.begin(), chunk.quads.end());
            }
        return result;
    }
};

TEST_CASE("detail brushes: paint, mask, restore and reopen the same placements") {
    Meadow m;
    REQUIRE(m.paint(Brush::Foliage, 201, {28, 28}, {8, 8}));
    REQUIRE(m.paint(Brush::Foliage, 202, {28, 28}, {1, 8}));
    auto& map = m.g.preview->map;
    REQUIRE(map.cover().size() == 64);
    for (const auto& c : map.cover()) CHECK(c.density == (c.cell.x == 28 ? 1.f : 4.f));
    REQUIRE(m.paint(Brush::Decal, 203, {31, 30}, {2, 1}));
    REQUIRE(m.g.preview->map.decor().size() == 2);
    CHECK(m.g.preview->map.decor()[0].surface == world::DecorSurface::Flat);
    CHECK(m.g.preview->map.decor()[0].zOffset == 1);
    m.g.biome.clusterSize = 4;
    REQUIRE(m.paint(Brush::Foliage, 201, {29, 28}));
    CHECK(m.g.brushes.size() == 1);
    bool thin = false, dense = false;
    for (const auto& c : m.g.preview->map.cover()) {
        if (c.cell.x == 28) continue;
        if (c.density < 4) thin = true;
        if (c.density > 4) dense = true;
    }
    CHECK(thin);
    CHECK(dense);
    const auto all = m.placements();
    REQUIRE(m.paint(Brush::Exclude, 201, {32, 28}, {1, 8}));
    CHECK(m.g.preview->map.decor().size() == 1);
    for (const auto& c : m.g.preview->map.cover()) CHECK(c.cell.x != 32);
    const auto path = m.placements();
    CHECK(path != all);
    REQUIRE(m.session.undo());
    CHECK(m.placements() == all);
    REQUIRE(m.session.redo());
    const auto bytes = m.session.document().serialize();
    REQUIRE(bytes);
    m.session = MapSession(MapDocument::open("details.tmj", *bytes));
    Geometry fresh;
    REQUIRE(fresh.refresh(m.session.document(), m.files));
    REQUIRE(fresh.brushes.size() == 1);
    const auto& preset = fresh.brushes.at({0, "Garden"});
    CHECK(preset.set == "flowers.tsj");
    CHECK(preset.density == 4);
    CHECK(preset.clusterSize == 4);
    CHECK(m.placements() == path);
    REQUIRE(m.paint(Brush::Exclude, 0, {32, 28}, {1, 8}));
    CHECK(m.placements() == all);
    REQUIRE(m.paint(Brush::Foliage, 0, {28, 28}, {8, 8}));
    CHECK(m.g.preview->map.cover().empty());
    CHECK(m.g.brushes.size() == 1);
}

TEST_CASE("detail brushes: reject invalid presets without changing the document") {
    Meadow m;
    const auto before = m.session.document().serialize();
    for (auto set : {"", "../flowers.tsj", "missing.tsj", "flowers.png"}) {
        m.g.biome.set = set;
        CHECK_FALSE(m.paint(Brush::Foliage, 201, {2, 2}));
    }
    m.g.biome.set = "flowers.tsj";
    for (int span : {-1, 33}) {
        m.g.biome.clusterSize = span;
        CHECK_FALSE(m.paint(Brush::Foliage, 201, {2, 2}));
    }
    m.g.biome.clusterSize = 4;
    for (float value : {0.f, -1.f, 33.f}) {
        m.g.biome.density = value;
        CHECK_FALSE(m.paint(Brush::Foliage, 201, {2, 2}));
    }
    m.g.biome.density = 1;
    m.g.biome.name.clear();
    CHECK_FALSE(m.paint(Brush::Foliage, 201, {2, 2}));
    CHECK_FALSE(m.paint(Brush::Decal, 199, {2, 2}));
    CHECK_FALSE(m.paint(Brush::Exclude, 0, {2, 2}));
    CHECK(m.session.document().serialize() == before);
}
} // namespace

namespace {
TEST_CASE("chapel kit: the two saved entrances are single undoable linked groups") {
    assets::Vfs files;
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/chapel"));
    for (bool rising : {false, true}) {
        MapSession session(MapDocument::open("blank.tmj", *files.readText("blank.tmj")));
        Geometry g;
        g.brush = Brush::Structure;
        g.rising = rising;
        g.name = rising ? "Vine court" : "Bell gate";
        if (rising)
            g.layout = "wall+ivy wall+window+roof wall+window+roof arch wall+ivy+roof wall+window "
                       "corner+roof wall";
        REQUIRE(g.refresh(session.document(), files));
        REQUIRE(g.plan(session.document(), files));
        for (const auto& plan : g.joins) {
            glm::ivec2 last{};
            for (const auto& piece : plan) {
                if (piece.parent < 0) {
                    CHECK(piece.a == last);
                    last = piece.b;
                } else {
                    const auto& host = plan.at(std::size_t(piece.parent));
                    CHECK(host.a == piece.a);
                    CHECK(host.b == piece.b);
                }
            }
        }
        REQUIRE(g.apply(session, files, 0, rising ? glm::ivec2(12, 16) : glm::ivec2(8, 12)));
        const auto expected = Json::parse(*files.readText(rising ? "vine.tmj" : "bell.tmj"));
        CHECK(session.document().root() == expected);
        const auto ids = session.selection();
        REQUIRE(ids.size() == g.joins[0].size());
        REQUIRE(session.selectGroup(ids.back()));
        CHECK(session.selection() == ids);
        REQUIRE(g.refresh(session.document(), files));
        CHECK(g.preview->colliders.size() == (rising ? 7u : 5u));
        for (const auto& wall : g.preview->colliders) {
            CHECK(wall.zBottom == 0);
            CHECK(wall.zTop == 48);
            CHECK(wall.points.size() == 2);
        }
        if (!rising) {
            CHECK(g.grid.moveFloor({{8, 11}, 0}, 1) == -1);
            CHECK(g.grid.moveFloor({{11, 11}, 0}, 1) == 0);
        }
        REQUIRE(session.undo());
        CHECK_FALSE(session.dirty());
        REQUIRE(session.redo());
        REQUIRE(session.duplicate(16, 16));
        const auto copies = session.selection();
        for (const int id : copies) {
            const auto& obj = *session.document().object(id);
            const auto* root = WorldWorkspace::property(obj, "structureRoot");
            REQUIRE(root);
            CHECK(*root == copies.front());
            const auto* host = WorldWorkspace::property(obj, "attachedTo");
            if (host) CHECK(host->get<int>() >= copies.front());
            if (obj.at("name") == "roof") {
                const auto* group = WorldWorkspace::property(obj, "roofGroup");
                REQUIRE(group);
                CHECK(*group == copies.front());
            }
        }
    }
}

TEST_CASE("chapel kit: invalid joins and unsafe placements leave no partial group") {
    assets::Vfs files;
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/chapel"));
    MapSession session(MapDocument::open("blank.tmj", *files.readText("blank.tmj")));
    Geometry g;
    g.brush = Brush::Structure;
    REQUIRE(g.refresh(session.document(), files));
    for (auto layout : {"", "bad", "window", "wall+wall", "wall+", "wall++ivy", "arch+roof",
                        "../ivy", "wall+corner"}) {
        g.layout = layout;
        CHECK_FALSE(g.apply(session, files, 0, {1, 1}));
        CHECK(g.joins[0].empty());
        CHECK(g.joins[1].empty());
    }
    g.layout = "wall corner wall";
    CHECK_FALSE(g.apply(session, files, 0, {22, 1}));
    CHECK_FALSE(g.apply(session, files, 0, {4, 0}));
    CHECK_FALSE(g.apply(session, files, 1, {4, 8}));
    g.preview->map.setLevel({5, 8}, 1);
    CHECK_FALSE(g.apply(session, files, 0, {4, 8}));
    g.preview->map.setLevel({5, 8}, 0);
    g.preview->map.setShape({5, 8}, world::CellShape::RampN);
    CHECK_FALSE(g.apply(session, files, 0, {4, 8}));
    g.kit = "invalid.json";
    for (auto layout :
         {"wrongAxis", "wrongSolid", "wrongSpan", "missing", "noRole", "zero", "wide"}) {
        g.layout = layout;
        CHECK_FALSE(g.plan(session.document(), files));
        CHECK(g.joins[0].empty());
        CHECK(g.joins[1].empty());
    }
    g.layout = "wall";
    g.kit = "chapel.json";
    g.prefabFolder = "missing";
    CHECK_FALSE(g.plan(session.document(), files));
    g.kit = "../chapel.json";
    CHECK_FALSE(g.plan(session.document(), files));
    CHECK_FALSE(session.dirty());
    CHECK_FALSE(session.canUndo());
}
} // namespace

TEST_CASE("interiors: two reversible cutaways share a validated structure root") {
    assets::Vfs files;
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/chapel"));
    MapSession s(MapDocument::open("bell.tmj", *files.readText("bell.tmj")));
    Geometry g;
    REQUIRE(g.refresh(s.document(), files));
    g.brush = Brush::Cutaway;
    g.size = {7, 4};
    g.name = "Nave";
    for (int bad : {0, 2, 9999}) {
        g.structureRoot = bad;
        CHECK_FALSE(g.apply(s, files, 0, {8, 8}));
    }
    g.structureRoot = 1;
    g.hideRoof = false;
    CHECK_FALSE(g.apply(s, files, 0, {8, 8}));
    CHECK_FALSE(s.canUndo());
    g.hideRoof = true;
    REQUIRE(g.apply(s, files, 0, {8, 8}));
    const auto nave = s.document().root();
    g.size = {4, 2};
    g.hideRoof = false;
    g.hideWalls = true;
    g.name = "Aisle";
    REQUIRE(g.apply(s, files, 0, {10, 9}));
    REQUIRE(s.undo());
    CHECK(s.document().root() == nave);
    REQUIRE(s.redo());
    REQUIRE(files.readText("interior.tmj"));
    CHECK(s.document().root() == Json::parse(*files.readText("interior.tmj")));
}

TEST_CASE("river route: a two-cell path extension grows its borders on reload") {
    assets::Vfs files;
    REQUIRE(files.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "games/river"));
    const std::string path = "maps/river.tmj";
    const auto text = files.readText(path);
    REQUIRE(text);
    MapSession s(MapDocument::open(path, *text));
    Geometry g;
    REQUIRE(g.refresh(s.document(), files));
    g.brush = Brush::Height;
    g.gid = 3;
    g.size = {2, 1};
    CHECK_FALSE(g.apply(s, files, 0, {19, 10}));
    CHECK_FALSE(s.dirty());
    REQUIRE(g.apply(s, files, 0, {14, 10}));
    const auto check = [&](bool extended) {
        auto doc = MapDocument::open(path, *s.document().serialize());
        auto tiled = world::parseTiledMap(*doc.serialize(), path, [&](std::string_view rel) {
            return files.read(*doc.resolve(rel));
        });
        REQUIRE(tiled);
        const auto style = scene::terrainStyleOf(*tiled);
        CHECK(style.transitions.size() == 46);
        const auto map = world::buildTileMap(*tiled).map;
        CHECK(map.terrain({15, 10}) == (extended ? 1 : 0));
        CHECK(map.terrain({15, 12}) == 2);
        const auto mesh = world::buildChunkGeometry(map, {0, 0}, style);
        auto top = [&](glm::ivec2 cell) {
            for (const auto& q : mesh.quads)
                if (q.cell == cell && q.surface == world::TerrainSurface::Top) return q.tile;
            return world::kNoTile;
        };
        REQUIRE(style.draw(top({15, 12})));
        CHECK(style.draw(top({15, 12}))->water);
        for (const auto& [cell, edge, corner] :
             {std::tuple{glm::ivec2(15, 9), 4u, 0u}, std::tuple{glm::ivec2(16, 9), 0u, 4u}}) {
            CHECK(map.topTile(cell) == world::kNoTile);
            const auto it = std::ranges::find_if(style.transitions, [&](const auto& rule) {
                return rule.edges == edge && rule.corners == corner;
            });
            REQUIRE(it != style.transitions.end());
            REQUIRE(it->tiles.size() == 1);
            CHECK((top(cell) == it->tiles.front()) == extended);
        }
    };
    check(true);
    REQUIRE(s.undo());
    check(false);
    REQUIRE(s.redo());
    check(true);
}
