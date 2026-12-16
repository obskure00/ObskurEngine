#pragma once

// Prefabs (ARCHITECTURE.md §7.3, roadmap M4.4): a JSON file that lists components and their
// field values, instantiated through entt::meta, so a prefab can use any reflected component.
//
//     {
//       "components": {
//         "Sprite":   { "pivot": [16, 30] },
//         "Animator": { "sheet": "hero.json", "clip": "idle", "direction": "S" },
//         "Body":     { "radius": 4, "height": 24 },
//         "PlayerControl": {}
//       }
//     }
//
// Field values: numbers and booleans for scalars, arrays for vectors (ivec2, vec2, vec3, u8vec4),
// names for registered enums (registerEnum), "#rrggbb" or "#aarrggbb" (Tiled's order) for an
// RGBA8 colour, text for string fields. A string given to an asset id field (Sprite::image,
// Animator::sheet) is a path relative to the prefab, loaded by its extension: `.png` as an image,
// `.json` as an Aseprite sprite sheet, `.wav`, `.flac`, `.mp3` or `.ogg` as a sound
// (AudioSource::sound). Overrides (a Tiled object's properties, §13.1) are merged
// over the prefab's values before any component is added, so construction hooks see the final
// values.

#include "sim/assets/asset_manager.hpp"

#include <entt/entity/registry.hpp>
#include <entt/meta/meta.hpp>
#include <glm/vec3.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {

class Scene;

// A field value as written in a prefab or a Tiled property.
struct FieldValue {
    enum class Kind : std::uint8_t { Bool, Number, Text, List };
    Kind kind = Kind::Number;
    bool flag = false;
    double number = 0.0;
    std::string text;
    std::vector<double> list;

    static FieldValue ofBool(bool v);
    static FieldValue ofNumber(double v);
    static FieldValue ofText(std::string v);
    static FieldValue ofList(std::vector<double> v);
};

struct PrefabField {
    std::string name;
    FieldValue value;
};

struct PrefabComponent {
    std::string type; // the component's registered name
    std::vector<PrefabField> fields;
    // Where relative asset paths in its fields start from (a prefab's or a map's virtual path).
    std::string base;
};

struct Prefab {
    std::string path;
    std::vector<PrefabComponent> components;
};

// Parses a prefab's JSON. nullopt (and *error) on malformed input.
std::optional<Prefab> parsePrefab(std::string_view json, std::string_view path,
                                  std::string* error = nullptr);

struct PrefabContext {
    // Loads the asset fields; without it they are left at their defaults (logged).
    assets::AssetManager* assets = nullptr;
    // Receives a handle for every asset loaded, which keeps them alive while the caller holds it.
    // Without it the entity keeps them itself, in an AssetRefs component.
    std::vector<assets::AnyHandle>* keep = nullptr;
};

// The assets an entity's components name (Sprite::image, Animator::sheet, ...), held for as long
// as the entity lives when it was made from a prefab without a keep list. Not serialised: the
// fields that name the assets are.
struct AssetRefs {
    std::vector<assets::AnyHandle> handles;
};

// Builds the components (prefab first, then overrides field by field) and adds them to e.
// Transform and PreviousTransform entries are ignored: the caller places the entity. Unknown
// components, fields and values are logged and skipped. Returns the number of components added.
int applyPrefab(entt::registry& registry, entt::entity e, const Prefab* prefab,
                std::span<const PrefabComponent> overrides, const PrefabContext& ctx);

// The value of a field of type `type` written as v (asset paths relative to base, loaded through
// ctx), or an empty any when v does not fit the type.
entt::meta_any convertField(const entt::meta_type& type, const FieldValue& v, std::string_view base,
                            const PrefabContext& ctx);

// A new entity at pos with the prefab's components (and the overrides).
entt::entity instantiate(Scene& scene, const Prefab& prefab, glm::vec3 pos,
                         const PrefabContext& ctx, std::span<const PrefabComponent> overrides = {});

} // namespace obskur::scene

namespace obskur::assets {
template <>
struct AssetTraits<scene::Prefab> {
    static constexpr const char* kName = "prefab";
    static std::optional<scene::Prefab> decode(LoadContext& ctx);
    static scene::Prefab placeholder() { return {}; }
};
} // namespace obskur::assets
