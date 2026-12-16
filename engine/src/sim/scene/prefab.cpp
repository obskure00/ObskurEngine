#include "sim/scene/prefab.hpp"

#include "core/log.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/sound.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>

namespace obskur::scene {

FieldValue FieldValue::ofBool(bool v) {
    FieldValue f;
    f.kind = Kind::Bool;
    f.flag = v;
    return f;
}
FieldValue FieldValue::ofNumber(double v) {
    FieldValue f;
    f.kind = Kind::Number;
    f.number = v;
    return f;
}
FieldValue FieldValue::ofText(std::string v) {
    FieldValue f;
    f.kind = Kind::Text;
    f.text = std::move(v);
    return f;
}
FieldValue FieldValue::ofList(std::vector<double> v) {
    FieldValue f;
    f.kind = Kind::List;
    f.list = std::move(v);
    return f;
}

namespace {

std::optional<FieldValue> fromJson(const nlohmann::json& j) {
    if (j.is_boolean()) return FieldValue::ofBool(j.get<bool>());
    if (j.is_number()) return FieldValue::ofNumber(j.get<double>());
    if (j.is_string()) return FieldValue::ofText(j.get<std::string>());
    if (j.is_array()) {
        std::vector<double> list;
        for (const auto& v : j) {
            if (!v.is_number()) return std::nullopt;
            list.push_back(v.get<double>());
        }
        return FieldValue::ofList(std::move(list));
    }
    return std::nullopt;
}

} // namespace

std::optional<Prefab> parsePrefab(std::string_view json, std::string_view path,
                                  std::string* error) {
    auto fail = [&](std::string why) -> std::optional<Prefab> {
        if (error) *error = std::move(why);
        return std::nullopt;
    };
    const nlohmann::json doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return fail("not a JSON object");
    const auto it = doc.find("components");
    if (it == doc.end() || !it->is_object()) return fail("missing \"components\" object");
    Prefab prefab;
    prefab.path = std::string(path);
    for (const auto& [name, fields] : it->items()) {
        if (!fields.is_object()) return fail("component " + name + " is not an object");
        PrefabComponent component;
        component.type = name;
        component.base = prefab.path;
        for (const auto& [field, value] : fields.items()) {
            auto v = fromJson(value);
            if (!v) return fail(name + "." + field + ": unsupported value");
            component.fields.push_back({field, std::move(*v)});
        }
        prefab.components.push_back(std::move(component));
    }
    return prefab;
}

namespace {

template <class T>
bool isType(const entt::meta_type& type) {
    return type.info().hash() == entt::type_hash<T>::value();
}

std::optional<double> numberOf(const FieldValue& v) {
    if (v.kind == FieldValue::Kind::Number) return v.number;
    if (v.kind == FieldValue::Kind::Bool) return v.flag ? 1.0 : 0.0;
    return std::nullopt;
}

template <class I>
std::optional<I> integerOf(const FieldValue& v) {
    const auto n = numberOf(v);
    if (!n || !std::isfinite(*n)) return std::nullopt;
    const double r = std::round(*n);
    if (r < static_cast<double>(std::numeric_limits<I>::lowest()) ||
        r > static_cast<double>(std::numeric_limits<I>::max())) {
        return std::nullopt;
    }
    return static_cast<I>(r);
}

template <class Vec>
std::optional<Vec> vectorOf(const FieldValue& v) {
    using C = typename Vec::value_type;
    if (v.kind != FieldValue::Kind::List ||
        v.list.size() != static_cast<std::size_t>(Vec::length()))
        return std::nullopt;
    Vec out{};
    for (int i = 0; i < static_cast<int>(Vec::length()); ++i) {
        out[i] = static_cast<C>(v.list[static_cast<std::size_t>(i)]);
    }
    return out;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "#rrggbb" or Tiled's "#aarrggbb" as RGBA8.
std::optional<glm::u8vec4> colourOf(std::string_view text) {
    if (!text.empty() && text.front() == '#') text.remove_prefix(1);
    if (text.size() != 6 && text.size() != 8) return std::nullopt;
    std::uint8_t bytes[4] = {0, 0, 0, 255};
    for (std::size_t i = 0; i < text.size() / 2; ++i) {
        const int hi = hexDigit(text[2 * i]);
        const int lo = hexDigit(text[2 * i + 1]);
        if (hi < 0 || lo < 0) return std::nullopt;
        bytes[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    if (text.size() == 6) return glm::u8vec4(bytes[0], bytes[1], bytes[2], 255);
    return glm::u8vec4(bytes[1], bytes[2], bytes[3], bytes[0]);
}

bool endsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// Loads an asset field's path; kNoAsset if it cannot.
std::optional<assets::AssetId> loadAsset(std::string_view relative, std::string_view base,
                                         const PrefabContext& ctx) {
    if (relative.empty()) return assets::kNoAsset;
    if (!ctx.assets) {
        log::warn("{}: no asset manager to load '{}'", base, relative);
        return std::nullopt;
    }
    const auto path = assets::resolveRelative(base, relative);
    if (!path) return std::nullopt;
    assets::AnyHandle handle;
    if (endsWith(*path, ".png")) {
        handle = ctx.assets->load<assets::Image>(*path);
    } else if (endsWith(*path, ".json")) {
        handle = ctx.assets->load<anim::SpriteSheet>(*path);
    } else if (assets::isSoundPath(*path)) {
        handle = ctx.assets->load<assets::SoundFile>(*path);
    } else {
        log::warn("{}: no asset type for '{}'", base, relative);
        return std::nullopt;
    }
    const assets::AssetId id = handle.id();
    if (ctx.keep) ctx.keep->push_back(std::move(handle));
    return id;
}

// The value of field type `type` written as v, or an empty any.
entt::meta_any convert(const entt::meta_type& type, const FieldValue& v, std::string_view base,
                       const PrefabContext& ctx) {
    if (const EnumInfo* info = enumInfo(type)) {
        std::optional<std::int64_t> value;
        if (v.kind == FieldValue::Kind::Text)
            value = info->find(v.text);
        else
            value = integerOf<std::int64_t>(v);
        if (!value || !info->make) return {};
        return info->make(*value);
    }
    if (isType<bool>(type)) {
        if (v.kind == FieldValue::Kind::Bool) return v.flag;
        if (v.kind == FieldValue::Kind::Number) return v.number != 0.0;
        return {};
    }
    if (isType<float>(type)) {
        if (auto n = numberOf(v)) return static_cast<float>(*n);
        return {};
    }
    if (isType<double>(type)) {
        if (auto n = numberOf(v)) return *n;
        return {};
    }
    if (isType<std::int32_t>(type)) {
        if (auto n = integerOf<std::int32_t>(v)) return *n;
        return {};
    }
    if (isType<std::uint32_t>(type)) {
        if (v.kind == FieldValue::Kind::Text) {
            if (auto id = loadAsset(v.text, base, ctx)) return *id;
            return {};
        }
        if (auto n = integerOf<std::uint32_t>(v)) return *n;
        return {};
    }
    if (isType<std::uint8_t>(type)) {
        if (auto n = integerOf<std::uint8_t>(v)) return *n;
        return {};
    }
    if (isType<std::int64_t>(type)) {
        if (auto n = integerOf<std::int64_t>(v)) return *n;
        return {};
    }
    if (isType<std::string>(type)) {
        if (v.kind == FieldValue::Kind::Text) return v.text;
        return {};
    }
    if (isType<glm::vec2>(type)) {
        if (auto x = vectorOf<glm::vec2>(v)) return *x;
        return {};
    }
    if (isType<glm::vec3>(type)) {
        if (auto x = vectorOf<glm::vec3>(v)) return *x;
        return {};
    }
    if (isType<glm::ivec2>(type)) {
        if (auto x = vectorOf<glm::ivec2>(v)) return *x;
        return {};
    }
    if (isType<glm::u8vec4>(type)) {
        if (v.kind == FieldValue::Kind::Text) {
            if (auto c = colourOf(v.text)) return *c;
            return {};
        }
        if (auto x = vectorOf<glm::u8vec4>(v)) return *x;
        return {};
    }
    return {};
}

void applyFields(entt::meta_any& instance, const PrefabComponent& component,
                 const PrefabContext& ctx) {
    const entt::meta_type type = instance.type();
    for (const PrefabField& field : component.fields) {
        const entt::meta_data data = type.data(entt::hashed_string::value(field.name.c_str()));
        if (!data) {
            log::warn("{}: {} has no field '{}'", component.base, component.type, field.name);
            continue;
        }
        entt::meta_any value = convert(data.type(), field.value, component.base, ctx);
        if (!value || !data.set(instance, value)) {
            log::warn("{}: bad value for {}.{}", component.base, component.type, field.name);
        }
    }
}

} // namespace

int applyPrefab(entt::registry& registry, entt::entity e, const Prefab* prefab,
                std::span<const PrefabComponent> overrides, const PrefabContext& given) {
    // Without a caller's keep list the entity holds its own assets (AssetRefs), so an image is
    // never released while a component still names its id.
    std::vector<assets::AnyHandle> own;
    PrefabContext ctx = given;
    if (ctx.keep == nullptr) ctx.keep = &own;
    // Build every component's value first (prefab order, then overrides' new types).
    std::vector<entt::meta_any> values;
    std::map<std::string, std::size_t, std::less<>> index;
    auto take = [&](const PrefabComponent& component) {
        if (component.type == "Transform" || component.type == "PreviousTransform") return;
        auto it = index.find(component.type);
        if (it == index.end()) {
            const entt::meta_type type = findComponent(component.type);
            if (!type || !type.func(kEmplaceFunc)) {
                log::warn("{}: unknown component '{}'", component.base, component.type);
                return;
            }
            entt::meta_any value = type.construct();
            if (!value) {
                log::warn("{}: cannot construct '{}'", component.base, component.type);
                return;
            }
            it = index.emplace(component.type, values.size()).first;
            values.push_back(std::move(value));
        }
        applyFields(values[it->second], component, ctx);
    };
    if (prefab) {
        for (const PrefabComponent& c : prefab->components) take(c);
    }
    for (const PrefabComponent& c : overrides) take(c);
    int added = 0;
    for (const entt::meta_any& value : values) {
        if (emplaceComponent(registry, e, value)) ++added;
    }
    if (!own.empty()) {
        auto& refs = registry.get_or_emplace<AssetRefs>(e);
        for (assets::AnyHandle& h : own) refs.handles.push_back(std::move(h));
    }
    return added;
}

entt::entity instantiate(Scene& scene, const Prefab& prefab, glm::vec3 pos,
                         const PrefabContext& ctx, std::span<const PrefabComponent> overrides) {
    const entt::entity e = scene.spawn(pos);
    applyPrefab(scene.registry(), e, &prefab, overrides, ctx);
    return e;
}

} // namespace obskur::scene

namespace obskur::assets {

std::optional<scene::Prefab> AssetTraits<scene::Prefab>::decode(LoadContext& ctx) {
    std::string error;
    const std::string_view text(reinterpret_cast<const char*>(ctx.bytes.data()), ctx.bytes.size());
    auto prefab = scene::parsePrefab(text, ctx.path, &error);
    if (!prefab) log::error("{}: {}", ctx.path, error);
    return prefab;
}

} // namespace obskur::assets
