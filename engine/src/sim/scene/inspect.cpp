#include "sim/scene/inspect.hpp"

#include "sim/scene/components.hpp"

#include <nlohmann/json.hpp>

#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_float3.hpp>
#include <glm/ext/vector_int2.hpp>
#include <glm/ext/vector_uint4_sized.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

namespace obskur::scene {
namespace {

template <class T>
bool isType(const entt::meta_type& type) {
    return type.info().hash() == entt::type_hash<T>::value();
}

// The components the inspector and saved prefabs leave out: placement and bookkeeping.
bool skipped(std::string_view type) {
    return type == "Transform" || type == "PreviousTransform" || type == "PersistentId" ||
           type == "PendingDestroy";
}

const void* elementOf(const entt::registry& registry, entt::entity e, const entt::meta_type& type) {
    if (!registry.valid(e)) return nullptr;
    const auto* storage = registry.storage(type.info().hash());
    if (storage == nullptr || !storage->contains(e)) return nullptr;
    return storage->value(e);
}

std::string hexColour(glm::u8vec4 c) {
    if (c.a == 255) return std::format("#{:02x}{:02x}{:02x}", c.r, c.g, c.b);
    return std::format("#{:02x}{:02x}{:02x}{:02x}", c.a, c.r, c.g, c.b); // Tiled's order
}

template <class Vec>
FieldValue listOf(const Vec& v) {
    std::vector<double> list;
    for (int i = 0; i < static_cast<int>(Vec::length()); ++i) list.push_back(double(v[i]));
    return FieldValue::ofList(std::move(list));
}

// A field's value as a prefab writes it, and the widget that edits it.
InspectedField readFieldImpl(const entt::meta_type& owner, const entt::meta_data& data,
                             const entt::meta_any& instance, const assets::AssetManager* assets) {
    InspectedField f;
    f.name = std::string(data.name());
    const entt::meta_type type = data.type();
    const entt::meta_any value = data.get(instance);
    if (const EnumInfo* info = enumInfo(type)) {
        f.widget = FieldWidget::Enum;
        f.enumInfo = info;
        // An enum's underlying value, through its integral conversion.
        std::int64_t raw = 0;
        if (auto v = value.allow_cast<std::int64_t>()) raw = v.cast<std::int64_t>();
        f.value = FieldValue::ofNumber(static_cast<double>(raw));
        for (const auto& [name, v] : info->values) {
            if (v == raw) f.value = FieldValue::ofText(name);
        }
        return f;
    }
    if (isType<bool>(type)) {
        f.widget = FieldWidget::Bool;
        f.value = FieldValue::ofBool(value.cast<bool>());
    } else if (isType<float>(type)) {
        f.widget = FieldWidget::Float;
        f.value = FieldValue::ofNumber(static_cast<double>(value.cast<float>()));
    } else if (isType<double>(type)) {
        f.widget = FieldWidget::Float;
        f.value = FieldValue::ofNumber(value.cast<double>());
    } else if (isType<std::int32_t>(type)) {
        f.widget = FieldWidget::Int;
        f.value = FieldValue::ofNumber(static_cast<double>(value.cast<std::int32_t>()));
    } else if (isType<std::uint32_t>(type)) {
        const auto n = value.cast<std::uint32_t>();
        if (isAssetField(owner, f.name)) {
            f.widget = FieldWidget::Asset;
            f.value = FieldValue::ofText(
                assets != nullptr && n != assets::kNoAsset ? assets->path(n) : std::string());
        } else {
            f.widget = FieldWidget::Int;
            f.value = FieldValue::ofNumber(static_cast<double>(n));
        }
    } else if (isType<std::uint8_t>(type)) {
        f.widget = FieldWidget::Int;
        f.value = FieldValue::ofNumber(static_cast<double>(value.cast<std::uint8_t>()));
    } else if (isType<std::int64_t>(type)) {
        f.widget = FieldWidget::Int;
        f.value = FieldValue::ofNumber(static_cast<double>(value.cast<std::int64_t>()));
    } else if (isType<std::string>(type)) {
        f.widget = FieldWidget::Text;
        f.value = FieldValue::ofText(value.cast<std::string>());
    } else if (isType<glm::vec2>(type)) {
        f.widget = FieldWidget::Vec2;
        f.value = listOf(value.cast<glm::vec2>());
    } else if (isType<glm::vec3>(type)) {
        f.widget = FieldWidget::Vec3;
        f.value = listOf(value.cast<glm::vec3>());
    } else if (isType<glm::ivec2>(type)) {
        f.widget = FieldWidget::IVec2;
        f.value = listOf(value.cast<glm::ivec2>());
    } else if (isType<glm::u8vec4>(type)) {
        f.widget = FieldWidget::Colour;
        f.value = FieldValue::ofText(hexColour(value.cast<glm::u8vec4>()));
    } else {
        f.widget = FieldWidget::Other;
        f.value = FieldValue::ofText("(" + std::string(type.info().name()) + ")");
    }
    return f;
}

char lower(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool containsNoCase(std::string_view text, std::string_view word) {
    return std::search(text.begin(), text.end(), word.begin(), word.end(),
                       [](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

std::vector<std::string_view> splitPath(std::string_view p) {
    std::vector<std::string_view> parts;
    while (!p.empty()) {
        const std::size_t slash = p.find('/');
        const std::string_view part = p.substr(0, slash);
        if (!part.empty() && part != ".") parts.push_back(part);
        if (slash == std::string_view::npos) break;
        p.remove_prefix(slash + 1);
    }
    return parts;
}

nlohmann::json toJson(const FieldValue& v) {
    switch (v.kind) {
    case FieldValue::Kind::Bool:
        return v.flag;
    case FieldValue::Kind::Number:
        return v.number;
    case FieldValue::Kind::Text:
        return v.text;
    case FieldValue::Kind::List:
        return v.list;
    }
    return nullptr;
}

} // namespace

InspectedField inspectField(const entt::meta_type& owner, const entt::meta_data& data,
                            const entt::meta_any& instance, const assets::AssetManager* assets) {
    return readFieldImpl(owner, data, instance, assets);
}

std::vector<InspectedComponent> inspect(const entt::registry& registry, entt::entity e,
                                        const assets::AssetManager* assets) {
    std::vector<InspectedComponent> out;
    if (!registry.valid(e)) return out;
    for (const entt::meta_type& type : registeredComponents()) {
        const auto* storage = registry.storage(type.info().hash());
        if (storage == nullptr || !storage->contains(e)) continue;
        InspectedComponent c{.type = std::string(type.name()), .fields = {}};
        // Tag components store no value.
        if (const void* element = storage->value(e); element != nullptr) {
            const entt::meta_any instance = type.from_void(element);
            for (auto&& [id, data] : type.data()) {
                c.fields.push_back(readFieldImpl(type, data, instance, assets));
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

bool setField(entt::registry& registry, entt::entity e, std::string_view component,
              std::string_view field, const FieldValue& value, const PrefabContext& ctx) {
    const entt::meta_type type = findComponent(component);
    if (!type) return false;
    const void* element = elementOf(registry, e, type);
    if (element == nullptr) return false;
    const entt::meta_data data = type.data(entt::hashed_string::value(std::string(field).c_str()));
    if (!data) return false;
    // A copy of the component, which the edit changes before it is applied. The whole value is
    // copied (an owning copy of the referenced element), so runtime state that is not reflected,
    // such as a Body's physics handle, survives the edit.
    const entt::meta_any current = type.from_void(element);
    entt::meta_any owned = current; // NOLINT(performance-unnecessary-copy-initialization)
    if (!owned) return false;
    const entt::meta_any converted = convertField(data.type(), value, "", ctx);
    if (!converted || !data.set(owned, converted)) return false;
    return emplaceComponent(registry, e, owned);
}

Prefab prefabFromEntity(const entt::registry& registry, entt::entity e, std::string_view path,
                        const assets::AssetManager* assets) {
    Prefab prefab;
    prefab.path = std::string(path);
    for (InspectedComponent& c : inspect(registry, e, assets)) {
        if (skipped(c.type)) continue;
        PrefabComponent out{.type = c.type, .fields = {}, .base = prefab.path};
        for (InspectedField& f : c.fields) {
            if (f.widget == FieldWidget::Other) continue;
            if (f.widget == FieldWidget::Asset) {
                if (f.value.text.empty()) continue; // no asset: the default
                f.value.text = relativeTo(path, f.value.text);
            }
            out.fields.push_back({f.name, std::move(f.value)});
        }
        prefab.components.push_back(std::move(out));
    }
    return prefab;
}

std::string prefabToJson(const Prefab& prefab) {
    nlohmann::ordered_json components = nlohmann::ordered_json::object();
    for (const PrefabComponent& c : prefab.components) {
        nlohmann::ordered_json fields = nlohmann::ordered_json::object();
        for (const PrefabField& f : c.fields) fields[f.name] = toJson(f.value);
        components[c.type] = std::move(fields);
    }
    nlohmann::ordered_json doc;
    doc["components"] = std::move(components);
    return doc.dump(2) + "\n";
}

std::string relativeTo(std::string_view from, std::string_view to) {
    std::vector<std::string_view> base = splitPath(from);
    if (!base.empty()) base.pop_back(); // from's file name
    const std::vector<std::string_view> target = splitPath(to);
    std::size_t common = 0;
    while (common < base.size() && common + 1 < target.size() && base[common] == target[common])
        ++common;
    std::string out;
    for (std::size_t i = common; i < base.size(); ++i) out += "../";
    for (std::size_t i = common; i < target.size(); ++i) {
        out += target[i];
        if (i + 1 < target.size()) out += '/';
    }
    return out;
}

std::string entityLabel(const entt::registry& registry, entt::entity e) {
    std::string label = std::format("#{}", static_cast<std::uint32_t>(entt::to_entity(e)));
    if (const auto* n = registry.try_get<Name>(e); n != nullptr && !n->name.empty()) {
        label += " " + n->name;
    }
    return label;
}

bool entityMatches(const entt::registry& registry, entt::entity e, std::string_view filter) {
    const std::string label = entityLabel(registry, e);
    std::vector<std::string> components;
    for (const entt::meta_type& type : registeredComponents()) {
        const auto* s = registry.storage(type.info().hash());
        if (s != nullptr && s->contains(e)) components.emplace_back(type.name());
    }
    while (!filter.empty()) {
        const std::size_t space = filter.find(' ');
        const std::string_view word = filter.substr(0, space);
        filter = space == std::string_view::npos ? std::string_view() : filter.substr(space + 1);
        if (word.empty()) continue;
        bool found = containsNoCase(label, word);
        for (const std::string& c : components) found = found || containsNoCase(c, word);
        if (!found) return false;
    }
    return true;
}

} // namespace obskur::scene
