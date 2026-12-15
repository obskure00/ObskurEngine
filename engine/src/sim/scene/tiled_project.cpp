#include "sim/scene/tiled_project.hpp"

#include "sim/scene/reflect.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <string_view>

namespace obskur::scene {

namespace {

using json = nlohmann::ordered_json;

template <class T>
bool isType(const entt::meta_type& type) {
    return type.info().hash() == entt::type_hash<T>::value();
}

std::string colourText(glm::u8vec4 c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", c.a, c.r, c.g, c.b);
    return buf;
}

// A member for a field: its Tiled type, property type and default, or null if not expressible.
json member(const entt::meta_type& owner, std::string_view name, const entt::meta_data& data,
            const entt::meta_any& instance) {
    const entt::meta_type type = data.type();
    const entt::meta_any value = data.get(instance);
    json m = {{"name", std::string(name)}};
    if (const EnumInfo* info = enumInfo(type)) {
        m["type"] = "string";
        m["propertyType"] = info->name;
        std::string text = info->values.empty() ? std::string() : info->values.front().first;
        // The default's name: compare through the enum's own values.
        for (const auto& [n, v] : info->values) {
            if (info->make && info->make(v) == value) {
                text = n;
                break;
            }
        }
        m["value"] = text;
        return m;
    }
    if (isAssetField(owner, name)) {
        m["type"] = "file";
        m["value"] = "";
        return m;
    }
    if (isType<bool>(type)) {
        m["type"] = "bool";
        m["value"] = value.cast<bool>();
    } else if (isType<float>(type)) {
        m["type"] = "float";
        m["value"] = value.cast<float>();
    } else if (isType<double>(type)) {
        m["type"] = "float";
        m["value"] = value.cast<double>();
    } else if (isType<std::int32_t>(type)) {
        m["type"] = "int";
        m["value"] = value.cast<std::int32_t>();
    } else if (isType<std::uint32_t>(type)) {
        m["type"] = "int";
        m["value"] = value.cast<std::uint32_t>();
    } else if (isType<std::uint8_t>(type)) {
        m["type"] = "int";
        m["value"] = value.cast<std::uint8_t>();
    } else if (isType<std::int64_t>(type)) {
        m["type"] = "int";
        m["value"] = value.cast<std::int64_t>();
    } else if (isType<std::string>(type)) {
        m["type"] = "string";
        m["value"] = value.cast<std::string>();
    } else if (isType<glm::vec2>(type)) {
        const auto v = value.cast<glm::vec2>();
        m["type"] = "class";
        m["propertyType"] = "vec2";
        m["value"] = json{{"x", v.x}, {"y", v.y}};
    } else if (isType<glm::vec3>(type)) {
        const auto v = value.cast<glm::vec3>();
        m["type"] = "class";
        m["propertyType"] = "vec3";
        m["value"] = json{{"x", v.x}, {"y", v.y}, {"z", v.z}};
    } else if (isType<glm::ivec2>(type)) {
        const auto v = value.cast<glm::ivec2>();
        m["type"] = "class";
        m["propertyType"] = "ivec2";
        m["value"] = json{{"x", v.x}, {"y", v.y}};
    } else if (isType<glm::u8vec4>(type)) {
        m["type"] = "color";
        m["value"] = colourText(value.cast<glm::u8vec4>());
    } else {
        return nullptr;
    }
    return m;
}

json vectorClass(int id, const char* name, const char* type, int axes) {
    static const char* kAxes[] = {"x", "y", "z"};
    json members = json::array();
    for (int i = 0; i < axes; ++i) {
        members.push_back({{"name", kAxes[i]}, {"type", type}, {"value", 0}});
    }
    return {{"id", id},
            {"name", name},
            {"type", "class"},
            {"color", "#ff808080"},
            {"drawFill", true},
            {"members", members},
            {"useAs", json::array({"property"})}};
}

} // namespace

std::string tiledProjectJson(const std::function<bool(std::string_view)>& include) {
    const auto wanted = [&](std::string_view name) { return !include || include(name); };
    json types = json::array();
    int id = 1;
    for (const EnumInfo* info : registeredEnums()) {
        if (!wanted(info->name)) continue;
        json values = json::array();
        for (const auto& [n, v] : info->values) values.push_back(n);
        types.push_back({{"id", id++},
                         {"name", info->name},
                         {"type", "enum"},
                         {"storageType", "string"},
                         {"values", values},
                         {"valuesAsFlags", false}});
    }
    types.push_back(vectorClass(id++, "ivec2", "int", 2));
    types.push_back(vectorClass(id++, "vec2", "float", 2));
    types.push_back(vectorClass(id++, "vec3", "float", 3));
    for (const entt::meta_type& type : registeredComponents()) {
        if (!wanted(type.name())) continue;
        const entt::meta_any instance = type.construct();
        json members = json::array();
        if (instance) {
            for (const std::string_view name : fieldNames(type)) {
                const entt::meta_data data =
                    type.data(entt::hashed_string::value(name.data(), name.size()));
                json m = member(type, name, data, instance);
                if (!m.is_null()) members.push_back(std::move(m));
            }
        }
        types.push_back({{"id", id++},
                         {"name", std::string(type.name())},
                         {"type", "class"},
                         {"color", "#ffa0a0a4"},
                         {"drawFill", true},
                         {"members", members},
                         {"useAs", json::array({"property", "object", "tile"})}});
    }
    const json project = {{"automappingRulesFile", ""},    {"commands", json::array()},
                          {"compatibilityVersion", 1100},  {"extensionsPath", "extensions"},
                          {"folders", json::array({"."})}, {"properties", json::array()},
                          {"propertyTypes", types}};
    return project.dump(4) + "\n";
}

} // namespace obskur::scene
