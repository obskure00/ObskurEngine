#include "editor/world_workspace.hpp"
#include "core/projection.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/world/terrain_geometry.hpp"
#include <cmath>
#include <glm/common.hpp>

namespace obskur::editor {
using Json = MapDocument::Json;

glm::vec2 WorldView::position(glm::vec2 pixelXY, float elevation, bool grid) const {
    const auto s = (pixelXY + origin) / density;
    const glm::vec2 xy{s.y + elevation + s.x * 0.5f, s.y + elevation - s.x * 0.5f};
    return grid ? glm::round(xy / 16.f) * 16.f : xy;
}

glm::vec2 WorldView::pixel(const Json& object, int floor) const {
    const glm::vec2 xy{object.at("x").get<float>(), object.at("y").get<float>()};
    float z = 0;
    if (const auto* value = WorldWorkspace::property(object, "z"); value && value->is_number())
        z = value->get<float>();
    else if (terrain && floor >= 0 && floor < terrain->floorCount() && xy.x >= 0 && xy.y >= 0 &&
             xy.x / float(terrain->tileSize()) < float(terrain->size().x) &&
             xy.y / float(terrain->tileSize()) < float(terrain->size().y)) {
        const glm::ivec2 cell(xy / float(terrain->tileSize()));
        if (terrain->contains(cell)) z = world::surfaceZ(*terrain, cell, xy, floor).value_or(0.f);
    }
    return project({xy, z}) * density - origin;
}

const Json* WorldWorkspace::property(const Json& object, const std::string& key) {
    if (object.contains("properties"))
        for (const auto& prop : object.at("properties"))
            if (prop.at("name") == key) return &prop.at("value");
    return nullptr;
}
int WorldWorkspace::story(const Json& item) {
    const auto* v = property(item, "floor");
    if (!v) return 0;
    return v->is_number() && *v >= 0 && *v <= 2147483647 ? v->get<int>() : -1;
}
std::string WorldWorkspace::kind(const Json& object) {
    for (auto key : {"class", "type"})
        if (object.contains(key) && object.at(key).is_string() && object.at(key) != "")
            return object.at(key).get<std::string>();
    return {};
}

WorldWorkspace::WorldWorkspace(const WorldView& view)
    : session(MapDocument::open(view.path,
                                view.files ? view.files->readText(view.path).value_or("") : "")) {
    if (!session.document().editable()) return;
    if (auto path = view.files->resolve(view.path)) {
        const std::filesystem::path relative(
            std::u8string(reinterpret_cast<const char8_t*>(view.path.data()), view.path.size()));
        for (auto it = view.files->mounts().rbegin(); it != view.files->mounts().rend(); ++it)
            if (*it / relative == *path) {
                project = *it;
                break;
            }
    }
    refresh(view);
    isolate(0);
}
void WorldWorkspace::refresh(const WorldView& view) {
    browser.clear();
    if (!view.files) return;
    for (const auto& path : view.files->list(view.folder, ".json")) {
        // VFS paths are UTF-8 even when the native filesystem uses a different encoding.
        const auto startOfName = path.find_last_of('/') + 1;
        const auto name = path.substr(startOfName, path.rfind('.') - startOfName);
        if (name.empty() || name.find_first_of("\\:") != std::string::npos || name == "Warp" ||
            name == "Spawn" || path != view.folder + "/" + name + ".json")
            continue;
        const auto prefab = scene::parsePrefab(view.files->readText(path).value_or(""), path);
        if (!prefab || prefab->components.empty()) continue;
        auto& entries = browser[name];
        for (const auto& component : prefab->components)
            for (const auto& field : component.fields) {
                const auto key = component.type + "." + field.name;
                if (field.value.kind == scene::FieldValue::Kind::Number)
                    entries[key] = field.value.number;
                if (field.value.kind == scene::FieldValue::Kind::Bool)
                    entries[key] = field.value.flag;
            }
    }
}
void WorldWorkspace::isolate(int index) {
    floor = index;
    cursor.reset();
    start.reset();
    session.select({});
    layer = 0;
    if (!session.document().editable()) return;
    for (const auto& l : session.document().root().at("layers"))
        if (l.at("type") == "objectgroup" && story(l) == floor && kind(l) == "Entities") {
            layer = l.at("id").get<int>();
            break;
        }
}

bool WorldWorkspace::place(const std::string& name, glm::vec2 xy) {
    const auto* target = session.document().layer(layer);
    if (!target || story(*target) != floor || kind(*target) != "Entities" ||
        !browser.contains(name) || !std::isfinite(xy.x) || !std::isfinite(xy.y))
        return false;
    return session.create(
        layer, {{"name", name}, {"type", name}, {"point", true}, {"x", xy.x}, {"y", xy.y}});
}

void WorldWorkspace::selectVisible(const WorldView& view, glm::ivec2 pixel) {
    const int id = view.pickFloor && view.terrain && view.terrain->floorCount() > 1
                       ? view.pickFloor(pixel, floor)
                   : view.pick ? view.pick(pixel)
                               : 0;
    session.select({});
    if (id && session.document().editable())
        for (const auto& l : session.document().root().at("layers"))
            if (story(l) == floor && l.at("type") == "objectgroup")
                for (const auto& o : l.at("objects"))
                    if (o.at("id") == id) {
                        session.select({id});
                        return;
                    }
}
void WorldWorkspace::marquee(const WorldView& view, glm::vec2 a, glm::vec2 b) {
    MapSession::Selection ids;
    const auto lo = glm::min(a, b), hi = glm::max(a, b);
    if (session.document().editable())
        for (const auto& l : session.document().root().at("layers"))
            if (story(l) == floor && l.at("type") == "objectgroup")
                for (const auto& o : l.at("objects")) {
                    const auto p = view.pixel(o, floor);
                    if (p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y)
                        ids.push_back(o.at("id").get<int>());
                }
    session.select(std::move(ids));
}
const WorldWorkspace::Fields* WorldWorkspace::fields() const {
    if (session.selection().size() != 1) return nullptr;
    const auto id = session.selection().front();
    for (const auto& l : session.document().root().at("layers"))
        if (story(l) == floor && kind(l) == "Entities" && l.at("type") == "objectgroup")
            for (const auto& o : l.at("objects"))
                if (o.at("id") == id) {
                    auto it = browser.find(kind(o));
                    if (it != browser.end()) return &it->second;
                }
    return nullptr;
}
bool WorldWorkspace::edit(const std::string& field, const Json& value) {
    const auto* entries = fields();
    if (!entries || !entries->contains(field)) return false;
    if (value.is_null()) return session.removeProperty(field);
    if (entries->at(field).is_boolean() ? !value.is_boolean() : !value.is_number()) return false;
    return session.setProperty(
        {{"name", field}, {"type", value.is_boolean() ? "bool" : "float"}, {"value", value}});
}
} // namespace obskur::editor
