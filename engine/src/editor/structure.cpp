#include "editor/geometry.hpp"
#include "sim/assets/image.hpp"
#include "sim/scene/prefab.hpp"

#include <limits>
#include <sstream>

namespace obskur::editor {
namespace {
using Json = MapSession::Json;

bool identifier(const std::string& s) {
    return !s.empty() && s.find_first_not_of(
                             "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
                             std::string::npos;
}

const Json& field(const Json& obj, const char* key) {
    static const Json missing;
    auto it = obj.find(key);
    return it == obj.end() ? missing : *it;
}

// Each prefab owns one upright, including its art, depth and physical span.
// Reject a mismatched pair before either diagonal can be stamped.
bool compatible(const assets::Vfs& files, const std::string& path, glm::ivec2 edge, bool solid,
                bool attachment) {
    const auto bytes = files.readText(path);
    if (!bytes || !scene::parsePrefab(*bytes, path)) return false;
    const auto obj = Json::parse(*bytes, nullptr, false);
    const auto& components = field(obj, "components");
    const auto& sprite = field(components, "Sprite");
    const auto& segment = field(components, "SegmentProp");
    const auto& image = field(sprite, "image");
    const auto& bias = field(sprite, "depthBias");
    const auto& height = field(segment, "height");
    if (components.size() != 2 || field(sprite, "kind") != "Segment" || !image.is_string() ||
        field(segment, "b") != Json::array({edge.x * 16, edge.y * 16}) ||
        field(segment, "solid") != solid || !height.is_number() || height <= 0 || height > 65535 ||
        (segment.contains("section") && field(segment, "section") != 0) ||
        (attachment && (!bias.is_number() || bias <= 0 || bias >= 1)))
        return false;
    const auto file = assets::resolveRelative(path, image.get<std::string>());
    if (!file) return false;
    const auto png = files.read(*file);
    if (!png) return false;
    const auto art = assets::decodePng(*png, *file);
    const int width = (edge.x - edge.y) * 16;
    if (!art || art->width != width || art->height <= width / 2) return false;
    // Pivot on the left foot. A rising section has its lowest point at the start.
    const int pivot = art->height - (edge.x ? width / 2 : 0);
    return field(sprite, "pivot") == Json::array({0, pivot});
}

void property(Json& node, const std::string& name, const std::string& type, const Json& value) {
    node["properties"].push_back({{"name", name}, {"type", type}, {"value", value}});
}
} // namespace

// Use the same prefab endpoint and height as the static SegmentProp collider.
// These lines exist only in the editor plan. Runtime physics owns its own segments.
void Geometry::previewWalls(const world::TiledMap& tiled, const assets::Vfs& files) {
    if (!preview) return;
    for (const auto* object : tiled.objectsIn("Entities")) {
        const auto role = world::propertyText(object->properties, "moduleRole");
        if ((role != "wall" && role != "corner") || !identifier(object->cls)) continue;
        const auto path = prefabFolder + "/" + object->cls + ".json";
        const auto prefab = Json::parse(files.readText(path).value_or(""), nullptr, false);
        const auto& segment = field(field(prefab, "components"), "SegmentProp");
        const auto& edge = field(segment, "b");
        const auto& height = field(segment, "height");
        if (!edge.is_array() || edge.size() != 2 || !edge[0].is_number() || !edge[1].is_number() ||
            !height.is_number() || field(segment, "solid") != true)
            continue;
        const glm::vec2 a(object->pos);
        const auto extent = glm::vec2(preview->map.size()) * 16.f;
        if (!(a.x >= 0 && a.y >= 0 && a.x < extent.x && a.y < extent.y)) continue;
        const auto level = world::surfaceZ(preview->map, glm::ivec2(a / 16.f), a, object->floor);
        const float z = object->hasZ ? object->pos.z : level.value_or(0.f);
        const glm::vec2 b = a + glm::vec2(edge[0].get<float>(), edge[1].get<float>());
        if (!(b.x >= 0 && b.y >= 0 && b.x <= extent.x && b.y <= extent.y && height > 0 &&
              height <= 65535))
            continue;
        preview->colliders.push_back({.objectId = object->id,
                                      .points = {a, b},
                                      .closed = false,
                                      .zBottom = z,
                                      .zTop = z + height.get<float>()});
    }
}

bool Geometry::plan(const MapDocument& doc, const assets::Vfs& files) {
    for (auto& list : joins) list.clear();
    const auto path = doc.resolve(kit);
    if (!path || !path->ends_with(".json") || layout.size() > 2048) return false;
    const auto modules = Json::parse(files.readText(*path).value_or(""), nullptr, false);
    if (!modules.is_object()) return false;
    std::vector<Piece> plans[2];
    for (int axis = 0; axis < 2; ++axis) {
        auto& list = plans[axis];
        glm::ivec2 start{};
        bool up = axis == 1;
        std::istringstream run(layout);
        std::string token;
        while (run >> token) {
            const int parent = static_cast<int>(list.size());
            const auto dir = up ? glm::ivec2(0, -1) : glm::ivec2(1, 0);
            std::istringstream parts(token);
            std::string key;
            bool turn = false;
            if (token.back() == '+') return false;
            while (std::getline(parts, key, '+')) {
                if (!identifier(key) || list.size() >= 128) return false;
                const auto& module = field(modules, key.c_str());
                const auto& count = field(module, "span");
                const auto& type = field(module, "role");
                const auto& prefabName = field(module, up ? "y" : "x");
                if (!count.is_number_unsigned() || count < 1 || count > 32 || !type.is_string() ||
                    !prefabName.is_string())
                    return false;
                const bool attached = static_cast<int>(list.size()) != parent;
                const bool solid = type == "wall" || type == "corner";
                if (attached ? (type != "window" && type != "ivy" && type != "roof")
                             : (!solid && type != "arch"))
                    return false;
                const auto edge = dir * count.get<int>();
                if (attached && start + edge != list[std::size_t(parent)].b) return false;
                const auto prefab = prefabName.get<std::string>();
                if (!identifier(prefab) || !compatible(files, prefabFolder + "/" + prefab + ".json",
                                                       edge, solid, attached))
                    return false;
                if (!attached) turn = type == "corner";
                list.push_back(
                    {prefab, type.get<std::string>(), start, start + edge, attached ? parent : -1});
            }
            start = list[std::size_t(parent)].b;
            if (turn) up = !up;
        }
        if (list.empty()) return false;
    }
    for (int i = 0; i < 2; ++i) joins[i] = std::move(plans[i]);
    return true;
}

bool Geometry::stamp(MapSession& session, const assets::Vfs& files, int floor, glm::ivec2 cell) {
    const auto& doc = session.document();
    if (!preview || floor < 0 || floor >= preview->map.floorCount() ||
        !preview->map.contains(cell) || doc.serialize() != source || !plan(doc, files))
        return false;
    const auto& map = preview->map;
    const auto& pieces = joins[rising ? 1 : 0];
    auto root = doc.root();
    const int layerId = root.at("nextlayerid").get<int>();
    const int first = root.at("nextobjectid").get<int>();
    if (layerId == std::numeric_limits<int>::max() ||
        first > std::numeric_limits<int>::max() - static_cast<int>(pieces.size()))
        return false;
    Json layer = {{"type", "objectgroup"},
                  {"class", "Entities"},
                  {"name", name.empty() ? "Structure" : name},
                  {"id", layerId},
                  {"x", 0},
                  {"y", 0}};
    property(layer, "floor", "int", floor);
    property(layer, "structureKit", "file", kit);
    property(layer, "layout", "string", layout);
    property(layer, "rising", "bool", rising);
    const int group = session.nextGroup();
    if (!group) return false;
    const auto level = map.level(cell, floor);
    if (level == world::kHole) return false;
    MapSession::Selection ids;
    for (const auto& p : pieces) {
        const auto a = cell + p.a;
        const auto b = cell + p.b;
        const auto dir = (a.x == b.x) ? glm::ivec2(0, -1) : glm::ivec2(1, 0);
        for (auto c = a;; c += dir) {
            if (!map.contains(c) || map.level(c, floor) != level ||
                map.shape(c, floor) != world::CellShape::Full)
                return false;
            if (c == b) break;
        }
        const int id = first + static_cast<int>(ids.size());
        Json obj = {{"id", id},      {"type", p.prefab}, {"name", p.role},
                    {"point", true}, {"x", 16 * a.x},    {"y", 16 * a.y}};
        property(obj, "obskurGroup", "int", group);
        property(obj, "structureRoot", "object", first);
        property(obj, "moduleRole", "string", p.role);
        if (p.parent >= 0) property(obj, "attachedTo", "object", first + p.parent);
        if (p.role == "roof") property(obj, "roofGroup", "object", first);
        layer["objects"].push_back(std::move(obj));
        ids.push_back(id);
    }
    root["layers"].push_back(std::move(layer));
    root["nextlayerid"] = layerId + 1;
    root["nextobjectid"] = first + static_cast<int>(ids.size());
    return session.commit(std::move(root), std::move(ids));
}
} // namespace obskur::editor
