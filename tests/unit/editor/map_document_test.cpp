#include "editor/map_document.hpp"
#include "editor/map_session.hpp"
#include "editor/world_workspace.hpp"
#include "sim/assets/vfs.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

namespace {
using obskur::editor::MapDocument;
using Json = MapDocument::Json;

constexpr auto path = "maps/town.tmj";
constexpr auto example = R"({
 "type":"map","version":"1.10","orientation":"isometric","infinite":false,
 "tilewidth":32,"tileheight":16,"width":1,"height":1,"nextobjectid":60,"nextlayerid":12,
 "tilesets":[{"firstgid":1,"source":"../terrain/set.tsj"}],
 "properties":[{"name":"door","type":"object","value":42}],
 "layers":[
  {"id":7,"type":"tilelayer","width":1,"height":1,"data":[2147483649],"unknown":["a",3]},
  {"id":2,"type":"objectgroup","objects":[{"id":42,"x":1.5,"y":-2,
    "properties":[{"name":"stats","type":"class","propertytype":"Stats","value":{"v":2}},
    {"name":"story","type":"file","value":"../text/story.ink"}]}]}],
 "plugin":{"key":"雪","data":[true,null,0.12]}
})";

void rejects(std::string_view bytes) {
    auto doc = MapDocument::open(path, bytes);
    CHECK_FALSE(doc.editable());
    CHECK_FALSE(doc.problem().empty());
    CHECK_FALSE(doc.serialize());
    CHECK_FALSE(doc.layer(7));
    CHECK_FALSE(doc.object(42));
    CHECK_FALSE(doc.externallyChanged(bytes));
}
} // namespace

TEST_CASE("map document preserves complete ordered source trees for Tiled fixtures and games") {
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(std::filesystem::path(OBSKUR_SOURCE_DIR)));
    for (const std::string file :
         {"tests/fixtures/tiled/features.tmj", "games/sample/maps/town.tmj",
          "games/sample/maps/crypt.tmj", "games/courtyard/maps/garden.tmj",
          "games/courtyard-dusk/maps/garden.tmj"}) {
        CAPTURE(file);
        auto original = vfs.readText(file);
        REQUIRE(original);
        auto doc = MapDocument::open(file, *original);
        REQUIRE_MESSAGE(doc.editable(), doc.problem());
        auto serialized = doc.serialize();
        REQUIRE(serialized);
        auto again = MapDocument::open(file, *serialized);
        CHECK(again.root() == Json::parse(*original));
        CHECK(again.serialize() == serialized);
    }
}

TEST_CASE(
    "map document resolves external references without changing file spelling or stable IDs") {
    auto doc = MapDocument::open("maps/./town.tmj", example);
    REQUIRE_MESSAGE(doc.editable(), doc.problem());
    CHECK(doc.path() == path);
    CHECK(doc.resolve("../terrain/set.tsj") == "terrain/set.tsj");
    CHECK(doc.resolve("images\\a.png") == "maps/images/a.png");
    for (auto bad :
         {"", "../../escape.tsj", "/etc/set.tsj", "C:\\bad.tsj", "https://example.test/a.tsj"})
        CHECK_FALSE(doc.resolve(bad));
    CHECK_FALSE(doc.layer(42));
    CHECK_FALSE(doc.object(2));
    REQUIRE(doc.layer(7));
    REQUIRE(doc.object(42));
    CHECK(doc.layer(7)->at("data").at(0) == 2147483649u);
    CHECK(doc.object(42)->at("x") == 1.5);
    REQUIRE(doc.serialize());
    CHECK(Json::parse(*doc.serialize()) == Json::parse(example));
    CHECK_FALSE(doc.externallyChanged(example));
    CHECK(doc.externallyChanged(std::string(example) + " "));
    CHECK(doc.externallyChanged(std::nullopt));
    CHECK(doc.externallyChanged(""));
    for (auto name : {"../other.tmj", "map.json", "/root.tmj", "C:/town.tmj"})
        CHECK_FALSE(MapDocument::open(name, example).serialize());
}

TEST_CASE("map document rejects ambiguous input and keeps unsupported documents read only") {
    for (auto input : {"", "{", "null", "[]", R"({"bad":0,"bad":1})"}) rejects(input);
    auto duplicate = std::string(example);
    duplicate.insert(duplicate.find("\"v\":2"), "\"v\":3,");
    rejects(duplicate);
    rejects(std::string(example) + '\0' + "ignored");
    auto oversized = std::string(example);
    oversized.replace(oversized.find("0.12"), 4, "18446744073709551617");
    rejects(oversized);
    const auto invalid = Json::parse(R"({
        "/orientation":"orthogonal","/infinite":true,"/type":"tileset","/version":"1.20",
        "/width":0,"/tileheight":32,"/layers":null,"/nextlayerid":7,"/nextobjectid":42,
        "/layers/1/id":7,"/layers/0/type":"group","/layers/0/data":[-1],
        "/layers/0/encoding":"base64","/layers/0/chunks":[],"/layers/0/width":2,
        "/layers/1/objects/0/id":-2,"/layers/1/objects/0/template":"../actor.tx",
        "/layers/1/objects/0/x":"5","/layers/1/objects/0/properties/1/value":"../../outside",
        "/tilesets/0/source":"../set.tsx","/tilesets/0/firstgid":0,"/properties":false
    })");
    for (const auto& [key, value] : invalid.items()) {
        CAPTURE(key);
        auto tree = Json::parse(example);
        tree[Json::json_pointer(key)] = value;
        rejects(tree.dump());
    }
    auto tree = Json::parse(example);
    // Multiplying these dimensions in 32 bits would wrap to the one stored tile.
    tree["layers"][0]["width"] = 641;
    tree["layers"][0]["height"] = 6700417;
    rejects(tree.dump());
    tree = Json::parse(example);
    auto extra = tree.at("layers").at(1);
    extra["id"] = 10;
    tree["layers"].push_back(extra);
    rejects(tree.dump());
    tree = Json::parse(example);
    tree["properties"].push_back(Json::parse(example)["properties"][0]);
    rejects(tree.dump());
}

namespace {
using obskur::editor::MapSave;
using obskur::editor::MapSession;
using Ids = MapSession::Selection;
namespace fs = std::filesystem;
struct ScratchMap {
    fs::path project =
        fs::temp_directory_path() /
        ("obskur-map-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = project / path;
    fs::path pending = project / "maps/town.tmj.obskur-pending";
    ScratchMap() {
        REQUIRE(fs::create_directory(project));
        REQUIRE(fs::create_directory(file.parent_path()));
        write(file, example);
    }
    static void write(const fs::path& target, const std::string& data) {
        std::ofstream out(target, std::ios::binary);
        out << data;
        out.close();
        REQUIRE(out.good());
    }
    static std::string read(const fs::path& source) {
        std::ifstream in(source, std::ios::binary);
        REQUIRE(in.good());
        return {std::istreambuf_iterator<char>(in), {}};
    }
    ~ScratchMap() {
        std::error_code ec;
        fs::remove_all(project, ec);
    }
};
Json prop(std::string name, std::string type, Json value) {
    return {{"name", name}, {"type", type}, {"value", value}};
}
} // namespace

TEST_CASE("map session mixed commands restore ordered documents and selections") {
    MapSession edit(MapDocument::open(path, example));
    CHECK_FALSE(edit.dirty());
    CHECK_FALSE(edit.undo());
    CHECK_FALSE(edit.redo());
    REQUIRE(edit.select({42}));
    auto start = edit.document().serialize();
    REQUIRE(edit.create(
        2, {{"id", 42}, {"x", 4}, {"y", 3}, {"plugin", {{"type", "object"}, {"value", 42}}}}));
    CHECK(edit.selection() == Ids{60});
    REQUIRE(edit.setProperty(prop("door", "object", 42)));
    REQUIRE(edit.select({42, 60}));
    REQUIRE(edit.group());
    REQUIRE(edit.select({}));
    REQUIRE(edit.selectGroup(60));
    CHECK(edit.selection() == Ids{42, 60});
    REQUIRE(edit.transform(2, -4, 90));
    CHECK(edit.document().object(42)->at("x") == 3.5);
    CHECK(edit.document().object(60)->at("rotation") == 90);
    REQUIRE(edit.setProperty(prop("locked", "bool", true)));
    REQUIRE(edit.setProperty(prop("locked", "bool", false)));
    REQUIRE(edit.removeProperty(std::string_view("lockedSuffix", 6)));
    REQUIRE(edit.duplicate(4, 5));
    CHECK(edit.selection() == Ids{61, 62});
    const auto& copy = *edit.document().object(62);
    CHECK(copy.at("properties").at(0).at("value") == 61);
    CHECK(copy.at("plugin").at("value") == 42);
    CHECK(copy.at("x") == 10);
    REQUIRE(edit.select({61}));
    CHECK_FALSE(edit.erase());
    REQUIRE(edit.select({61, 62}));
    REQUIRE(edit.erase());
    CHECK(edit.selection().empty());
    REQUIRE(edit.selectGroup(42));
    REQUIRE(edit.ungroup());
    REQUIRE(edit.selectGroup(42));
    CHECK(edit.selection() == Ids{42});
    CHECK(edit.dirty());
    const auto finish = edit.document().serialize();
    int count = 0;
    while (edit.undo()) ++count;
    CHECK(count == 10);
    CHECK(edit.document().serialize() == start);
    CHECK(edit.selection() == Ids{42});
    CHECK_FALSE(edit.dirty());
    while (edit.redo()) --count;
    CHECK(count == 0);
    CHECK(edit.document().serialize() == finish);
    CHECK(edit.selection() == Ids{42});
    REQUIRE(edit.undo());
    REQUIRE(edit.transform(1, 1));
    CHECK_FALSE(edit.canRedo());
}

TEST_CASE("map session rejected edits leave the working tree and history alone") {
    MapSession edit(MapDocument::open(path, example));
    CHECK_FALSE(edit.create(7, {{"x", 1}, {"y", 2}}));
    CHECK_FALSE(edit.create(2, {{"x", 1}}));
    CHECK_FALSE(edit.group());
    CHECK_FALSE(edit.duplicate(0, 0));
    CHECK_FALSE(edit.erase());
    CHECK_FALSE(edit.select({42, 42}));
    CHECK_FALSE(edit.selectGroup(99));
    REQUIRE(edit.select({42}));
    CHECK_FALSE(edit.select({42, 99}));
    CHECK(edit.selection() == Ids{42});
    CHECK_FALSE(edit.erase()); // map-level door reference
    CHECK_FALSE(edit.group());
    CHECK_FALSE(edit.removeProperty("missing"));
    CHECK_FALSE(edit.transform(0, 0));
    CHECK_FALSE(edit.transform(std::numeric_limits<double>::infinity(), 1));
    CHECK_FALSE(edit.duplicate(0, std::numeric_limits<double>::quiet_NaN()));
    for (auto invalid :
         {prop("obskurGroup", "int", 1), prop("p", "file", "../../escape"),
          prop("p", "object", 123), prop("p", "bool", 0), prop("p", "int", .5),
          prop("p", "float", false), prop("p", "class", "bad"), prop("p", "color", 42),
          prop("p", "unknown", 0), prop("", "string", "x"), Json::object()}) {
        CHECK_FALSE(edit.setProperty(invalid));
    }
    CHECK_FALSE(edit.dirty());
    CHECK_FALSE(edit.canUndo());
    auto tree = Json::parse(example);
    tree["nextobjectid"] = std::numeric_limits<int>::max();
    MapSession full(MapDocument::open(path, tree.dump()));
    REQUIRE(full.select({42}));
    CHECK_FALSE(full.create(2, {{"x", 4}, {"y", 5}}));
    CHECK_FALSE(full.duplicate(1, 2));
    MapSession broken(MapDocument::open(path, "{}"));
    CHECK(broken.title() == "maps/town.tmj [read-only]");
    CHECK_FALSE(broken.select({42}));
    CHECK_FALSE(broken.create(2, {{"x", 1}, {"y", 1}}));
    CHECK(broken.save({}) == MapSave::Invalid);
}

TEST_CASE("map session publishes a whole file and tracks the saved undo boundary") {
    ScratchMap disk;
    MapSession edit(MapDocument::open(path, example));
    CHECK(edit.save(disk.project) == MapSave::Unchanged);
    REQUIRE(edit.select({42}));
    REQUIRE(edit.transform(3, 4));
    const auto expected = *edit.document().serialize();
    CHECK(edit.title() == "maps/town.tmj *");
    REQUIRE(edit.save(disk.project) == MapSave::Saved);
    CHECK(edit.title() == path);
    CHECK_FALSE(edit.dirty());
    CHECK_FALSE(fs::exists(disk.pending));
    CHECK(ScratchMap::read(disk.file) == expected);
    CHECK_FALSE(edit.document().externallyChanged(expected));
    REQUIRE(edit.undo());
    CHECK(edit.dirty());
    REQUIRE(edit.redo());
    CHECK_FALSE(edit.dirty());
    REQUIRE(edit.undo());
    CHECK(edit.save(disk.project) == MapSave::Saved);
    CHECK(Json::parse(ScratchMap::read(disk.file)) == Json::parse(example));
}

TEST_CASE("map session reopens a staged interruption without truncating the original") {
    ScratchMap disk;
    std::string expected;
    {
        MapSession edit(MapDocument::open(path, example));
        REQUIRE(edit.select({42}));
        REQUIRE(edit.transform(-2, 1));
        expected = *edit.document().serialize();
        REQUIRE(edit.stage(disk.project) == MapSave::Staged);
    }
    REQUIRE(ScratchMap::read(disk.file) == example);
    MapSession recovered(MapDocument::open(path, example));
    REQUIRE(recovered.recover(disk.project));
    CHECK(recovered.dirty());
    CHECK_FALSE(recovered.recover(disk.project));
    CHECK(recovered.save(disk.project) == MapSave::RecoveryPending);
    REQUIRE(recovered.publish(disk.project) == MapSave::Saved);
    CHECK(ScratchMap::read(disk.file) == expected);
    CHECK_FALSE(recovered.recover(disk.project));
}

TEST_CASE("map session keeps both copies after an external Tiled edit or lost file") {
    ScratchMap disk;
    MapSession edit(MapDocument::open(path, example));
    REQUIRE(edit.select({42}));
    REQUIRE(edit.transform(2, 3));
    const auto expected = *edit.document().serialize();
    REQUIRE(edit.stage(disk.project) == MapSave::Staged);
    SUBCASE("external edit") {
        std::string external = std::string(example) + "\n";
        ScratchMap::write(disk.file, external);
        CHECK(edit.publish(disk.project) == MapSave::Conflict);
        CHECK(ScratchMap::read(disk.file) == external);
        MapSession rival(MapDocument::open(path, external));
        CHECK_FALSE(rival.recover(disk.project));
    }
    SUBCASE("original removed") {
        REQUIRE(fs::remove(disk.file));
        CHECK(edit.publish(disk.project) == MapSave::Conflict);
        CHECK_FALSE(fs::exists(disk.file));
    }
    SUBCASE("document changed after staging") {
        REQUIRE(edit.transform(1, 1));
        CHECK(edit.publish(disk.project) == MapSave::Invalid);
        CHECK(ScratchMap::read(disk.file) == example);
    }
    SUBCASE("interrupted publication") {
        REQUIRE(fs::create_directory(disk.pending / "publishing"));
        CHECK(edit.publish(disk.project) == MapSave::RecoveryPending);
        CHECK(ScratchMap::read(disk.file) == example);
    }
    CHECK(edit.dirty());
    CHECK(ScratchMap::read(disk.pending / "edited") == expected);
    CHECK(ScratchMap::read(disk.pending / "original") == example);
}

TEST_CASE("map session fails closed for incomplete or malformed recovery data") {
    ScratchMap disk;
    MapSession edit(MapDocument::open(path, example));
    REQUIRE(edit.select({42}));
    REQUIRE(edit.transform(2, 3));
    CHECK(edit.save(disk.project / "missing") == MapSave::IoError);
    REQUIRE(edit.stage(disk.project) == MapSave::Staged);
    SUBCASE("incomplete") {
        REQUIRE(fs::remove(disk.pending / "ready"));
    }
    SUBCASE("damaged") {
        ScratchMap::write(disk.pending / "edited", "{");
    }
    MapSession restored(MapDocument::open(path, example));
    CHECK_FALSE(restored.recover(disk.project));
    CHECK(edit.publish(disk.project) == MapSave::Invalid);
    CHECK(ScratchMap::read(disk.file) == example);
}

TEST_CASE("map session retains unrelated files and refuses symlink destinations") {
    ScratchMap disk;
    MapSession edit(MapDocument::open(path, example));
    REQUIRE(edit.select({42}));
    REQUIRE(edit.transform(2, 3));
    SUBCASE("keep unrelated recovery material") {
        REQUIRE(edit.stage(disk.project) == MapSave::Staged);
        ScratchMap::write(disk.pending / "notes", "local");
        REQUIRE(edit.publish(disk.project) == MapSave::Saved);
        CHECK(ScratchMap::read(disk.pending / "notes") == "local");
    }
#ifndef _WIN32
    SUBCASE("symlink map") {
        auto other = disk.project / "other.tmj";
        fs::rename(disk.file, other);
        fs::create_symlink(other, disk.file);
        CHECK(edit.save(disk.project) == MapSave::Invalid);
        CHECK(ScratchMap::read(other) == example);
    }
    SUBCASE("symlink pending") {
        fs::create_directory_symlink(disk.project, disk.pending);
        CHECK(edit.save(disk.project) == MapSave::Invalid);
        CHECK_FALSE(fs::exists(disk.project / "original"));
    }
#endif
}

TEST_CASE("world workspace inverse projection, free placement and floor heights") {
    obskur::world::TileMap terrain({.size = {3, 3}, .floors = 2});
    terrain.setLevel({1, 1}, 2, 1);
    for (float density : {1.f, 4.f}) {
        obskur::editor::WorldView view;
        view.terrain = &terrain;
        view.origin = {-53, 27};
        view.density = density;
        Json obj = {{"x", 18.25}, {"y", 27}};
        auto p = view.pixel(obj, 1);
        CHECK(view.position(p, 32, false) == glm::vec2(18.25f, 27));
        CHECK(view.position(p, 32, true) == glm::vec2(16, 32));
        CHECK(view.pixel(obj, 0) == p + glm::vec2(0, 32 * density));
        obj["properties"] = Json::array({{{"name", "z"}, {"value", 4}}});
        CHECK(view.position(view.pixel(obj, 1), 4, false) == glm::vec2(18.25f, 27));
        CHECK(view.position(view.pixel(obj, 0), 4, false) == glm::vec2(18.25f, 27));
    }
}

TEST_CASE("world workspace isolates floors, validates drops and keeps linked scalar overrides") {
    ScratchMap disk;
    auto tree = Json::parse(example);
    tree["layers"][1]["class"] = "Entities";
    tree["layers"].push_back(
        {{"id", 3},
         {"type", "objectgroup"},
         {"class", "Entities"},
         {"properties", Json::array({{{"name", "floor"}, {"type", "int"}, {"value", 1}}})},
         {"objects", Json::array()}});
    disk.write(disk.file, tree.dump());
    auto dir = disk.project / "prefabs";
    REQUIRE(fs::create_directory(dir));
    const auto base =
        R"({"components":{"Light":{"intensity":3,"enabled":true,"color":"#ffaabb"}}})";
    for (auto name : {"Lamp.json", "Spawn.json", "Warp.json"}) disk.write(dir / name, base);
    disk.write(dir / "Broken.json", "{");
    obskur::assets::Vfs files;
    REQUIRE(files.mount(disk.project));
    obskur::editor::WorldView view;
    view.files = &files;
    view.path = path;
    view.folder = "prefabs";
    view.pick = [](glm::ivec2 p) { return p.x; };
    obskur::editor::WorldWorkspace w(view);
    REQUIRE(w.project == disk.project);
    REQUIRE(w.browser.size() == 1);
    REQUIRE(w.layer == 2);
    CHECK_FALSE(w.place("../Lamp", {0, 0}));
    CHECK_FALSE(w.place("Lamp", {std::numeric_limits<float>::infinity(), 0}));
    CHECK_FALSE(w.session.dirty());
    REQUIRE(w.place("Lamp", {20, 20}));
    CHECK(w.session.selection() == Ids{60});
    CHECK_FALSE(w.edit("Light.color", 1));
    CHECK_FALSE(w.edit("Light.enabled", 2));
    CHECK_FALSE(w.edit("Light.intensity", true));
    REQUIRE(w.edit("Light.enabled", false));
    REQUIRE(w.edit("Light.intensity", 5));
    REQUIRE(w.edit("Light.enabled", nullptr));
    CHECK_FALSE(w.property(*w.session.document().object(60), "Light.enabled"));
    w.isolate(1);
    CHECK(w.session.selection().empty());
    CHECK_FALSE(w.edit("Light.enabled", false));
    REQUIRE(w.layer == 3);
    REQUIRE(w.place("Lamp", {20, 20}));
    w.selectVisible(view, {60, 0});
    CHECK(w.session.selection().empty());
    w.selectVisible(view, {61, 0});
    CHECK(w.session.selection() == Ids{61});
    w.selectVisible(view, {0, 0});
    CHECK(w.session.selection().empty());
    obskur::world::TileMap stacked({.size = {8, 8}, .floors = 2});
    view.terrain = &stacked;
    view.pickFloor = [](glm::ivec2, int floor) { return floor == 1 ? 61 : 60; };
    w.selectVisible(view, {60, 0});
    CHECK(w.session.selection() == Ids{61});
    w.marquee(view, {50, 50}, {-50, -50});
    CHECK(w.session.selection() == Ids{61});
    w.isolate(0);
    w.selectVisible(view, {61, 0});
    CHECK(w.session.selection() == Ids{60});
    w.marquee(view, {-50, -50}, {50, 50});
    CHECK(w.session.selection() == Ids{42, 60});
    CHECK_FALSE(w.edit("Light.intensity", 6));
    w.isolate(2);
    CHECK_FALSE(w.place("Lamp", {0, 0}));
    w.layer = 2;
    CHECK_FALSE(w.place("Lamp", {0, 0}));
    disk.write(dir / "Lamp.json", "{}");
    w.refresh(view);
    CHECK(w.browser.empty());
    disk.write(disk.file, "{}");
    obskur::editor::WorldWorkspace bad(view);
    CHECK_FALSE(bad.session.document().editable());
    CHECK_FALSE(bad.place("Lamp", {0, 0}));
}
