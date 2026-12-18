#include "editor/map_document.hpp"
#include "sim/assets/vfs.hpp"

#include <doctest/doctest.h>

#include <filesystem>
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
