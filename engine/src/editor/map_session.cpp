#include "editor/map_session.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace obskur::editor {
namespace {
using Json = MapDocument::Json;
constexpr auto groupKey = "obskurGroup";
bool has(const MapSession::Selection& ids, int id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

template <class Tree, class Function>
void eachObject(Tree& tree, Function visit) {
    for (auto& layer : tree.at("layers"))
        if (layer.at("type") == "objectgroup")
            for (auto& object : layer.at("objects"))
                visit(object, object.at("id").template get<int>());
}

const Json* groupValue(const Json& object) {
    if (object.contains("properties"))
        for (const auto& prop : object.at("properties"))
            if (prop.at("name") == groupKey) return &prop.at("value");
    return nullptr;
}

void updateProperty(Json& object, std::string_view name, const Json* value) {
    if (!object.contains("properties")) {
        if (!value) return;
        object["properties"] = Json::array();
    }
    auto& props = object.at("properties");
    auto pos = std::find_if(props.begin(), props.end(), [&](const Json& prop) {
        return prop.at("name").get_ref<const std::string&>() == name;
    });
    if (pos == props.end()) {
        if (value) props.push_back(*value);
    } else if (value)
        *pos = *value;
    else
        props.erase(pos);
}

// Only Tiled's typed properties are references. Preserve opaque plugin and class data.
template <class Function>
void references(Json& node, Function visit) {
    if (node.contains("properties"))
        for (auto& prop : node.at("properties"))
            if (prop.contains("type") && prop.at("type") == "object" &&
                prop.at("value").is_number_integer())
                visit(prop.at("value"));
}
bool moveObject(Json& object, double dx, double dy, double degrees) {
    if (object.contains("rotation") && !object.at("rotation").is_number()) return false;
    const auto x = object.at("x").get<double>() + dx;
    const auto y = object.at("y").get<double>() + dy;
    const auto angle = object.value("rotation", 0.0) + degrees;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(angle)) return false;
    if (dx != 0) object["x"] = x;
    if (dy != 0) object["y"] = y;
    if (degrees != 0) object["rotation"] = angle;
    return true;
}
} // namespace

MapSession::MapSession(MapDocument source)
    : document_(std::move(source)), saved_(document_.serialize().value_or("")) {}

bool MapSession::commit(Json tree, Selection ids) {
    if (!document_.editable()) return false;
    try {
        // Reuse every import guard, including path and ID checks. Dumping nonfinite
        // JSON numbers would silently produce null, so also check the parsed tree.
        const auto bytes = tree.dump();
        auto next = MapDocument::open(document_.path_, bytes);
        if (!next.editable() || next.root_ != tree || bytes == document_.root_.dump()) return false;
    } catch (const Json::exception&) {
        return false;
    }
    undo_.push_back({std::move(document_.root_), std::move(selection_)});
    document_.root_ = std::move(tree);
    selection_ = std::move(ids);
    redo_.clear();
    dirty_ = document_.serialize() != saved_;
    return true;
}
bool MapSession::transfer(std::vector<State>& from, std::vector<State>& to) {
    if (from.empty()) return false;
    to.push_back({std::move(document_.root_), std::move(selection_)});
    document_.root_ = std::move(from.back().root);
    selection_ = std::move(from.back().selection);
    from.pop_back();
    dirty_ = document_.serialize() != saved_;
    return true;
}
bool MapSession::undo() {
    return transfer(undo_, redo_);
}
bool MapSession::redo() {
    return transfer(redo_, undo_);
}

bool MapSession::select(Selection ids) {
    std::set<int> unique;
    for (int id : ids)
        if (!document_.object(id) || !unique.insert(id).second) return false;
    selection_ = std::move(ids);
    return true;
}
bool MapSession::selectGroup(int member) {
    const auto* obj = document_.object(member);
    if (!obj) return false;
    const auto* key = groupValue(*obj);
    if (!key) return select({member});
    Selection ids;
    eachObject(document_.root(), [&](const Json& o, int id) {
        const auto* k = groupValue(o);
        if (k && *k == *key) ids.push_back(id);
    });
    return select(std::move(ids));
}

bool MapSession::create(int layer, Json object) {
    if (!object.is_object() || !document_.layer(layer)) return false;
    auto tree = document_.root();
    int next = tree.at("nextobjectid").get<int>();
    if (next == std::numeric_limits<int>::max()) return false;
    for (auto& l : tree.at("layers")) {
        if (l.at("id") != layer || l.at("type") != "objectgroup") continue;
        object["id"] = next;
        l.at("objects").push_back(std::move(object));
        tree["nextobjectid"] = next + 1;
        return commit(std::move(tree), {next});
    }
    return false;
}

bool MapSession::erase() {
    if (selection_.empty()) return false;
    auto tree = document_.root();
    for (auto& layer : tree.at("layers")) {
        if (layer.at("type") != "objectgroup") continue;
        auto& objects = layer.at("objects");
        objects.erase(
            std::remove_if(objects.begin(), objects.end(),
                           [&](const Json& o) { return has(selection_, o.at("id").get<int>()); }),
            objects.end());
    }
    bool dangling = false;
    const auto check = [&](const Json& value) {
        for (int id : selection_)
            if (value == id) dangling = true;
    };
    references(tree, check);
    for (auto& layer : tree.at("layers")) references(layer, check);
    eachObject(tree, [&](Json& obj, int) { references(obj, check); });
    return !dangling && commit(std::move(tree), {});
}

bool MapSession::transform(double dx, double dy, double degrees) {
    if (selection_.empty()) return false;
    auto tree = document_.root();
    bool ok = true;
    eachObject(tree, [&](Json& obj, int id) {
        if (has(selection_, id) && !moveObject(obj, dx, dy, degrees)) ok = false;
    });
    return ok && commit(std::move(tree), selection_);
}

bool MapSession::duplicate(double dx, double dy) {
    if (selection_.empty()) return false;
    auto tree = document_.root();
    int next = tree.at("nextobjectid").get<int>();
    std::map<int, int> remap;
    Selection ids;
    for (int id : selection_) {
        if (next == std::numeric_limits<int>::max()) return false;
        remap[id] = next;
        ids.push_back(next++);
    }
    for (auto& layer : tree.at("layers")) {
        if (layer.at("type") != "objectgroup") continue;
        auto& objects = layer.at("objects");
        const auto count = objects.size();
        for (std::size_t i = 0; i < count; ++i) {
            auto obj = objects[i];
            auto it = remap.find(obj.at("id").get<int>());
            if (it == remap.end()) continue;
            obj["id"] = it->second;
            if (!moveObject(obj, dx, dy, 0)) return false;
            updateProperty(obj, groupKey, nullptr);
            references(obj, [&](Json& ref) {
                for (auto [oldId, newId] : remap)
                    if (ref == oldId) {
                        ref = newId;
                        break;
                    }
            });
            objects.push_back(std::move(obj));
        }
    }
    tree["nextobjectid"] = next;
    return commit(std::move(tree), std::move(ids));
}

bool MapSession::property(std::string_view name, const Json* value) {
    if (selection_.empty() || name.empty()) return false;
    auto tree = document_.root();
    eachObject(tree, [&](Json& o, int id) {
        if (has(selection_, id)) updateProperty(o, name, value);
    });
    return commit(std::move(tree), selection_);
}
bool MapSession::setProperty(Json prop) {
    if (!prop.contains("name") || !prop["name"].is_string() || prop["name"] == groupKey ||
        !prop.contains("type") || !prop["type"].is_string() || !prop.contains("value"))
        return false;
    const auto& value = prop.at("value");
    const auto& kind = prop.at("type");
    if (kind == "object") {
        if (!value.is_number_integer() || value < 0 || value > std::numeric_limits<int>::max() ||
            (value != 0 && !document_.object(value.get<int>())))
            return false;
    } else if (kind == "int") {
        if (!value.is_number_integer()) return false;
    } else if (kind == "float") {
        if (!value.is_number()) return false;
    } else if (kind == "bool") {
        if (!value.is_boolean()) return false;
    } else if (kind == "class") {
        if (!value.is_object()) return false;
    } else if (kind == "file" || kind == "color" || kind == "string") {
        if (!value.is_string()) return false;
    } else
        return false;
    return property(prop["name"].get<std::string>(), &prop);
}
bool MapSession::removeProperty(std::string_view name) {
    return name != groupKey && property(name, nullptr);
}
int MapSession::nextGroup() const {
    int highest = 0;
    eachObject(document_.root(), [&](const Json& obj, int) {
        if (const auto* key = groupValue(obj); key && key->is_number_integer() && *key > highest &&
                                               *key <= std::numeric_limits<int>::max())
            highest = key->get<int>();
    });
    return highest == std::numeric_limits<int>::max() ? 0 : highest + 1;
}
bool MapSession::group() {
    if (selection_.size() < 2) return false;
    const int id = nextGroup();
    if (!id) return false;
    Json prop = {{"name", groupKey}, {"type", "int"}, {"value", id}};
    return property(groupKey, &prop);
}
bool MapSession::ungroup() {
    return property(groupKey, nullptr);
}
} // namespace obskur::editor
