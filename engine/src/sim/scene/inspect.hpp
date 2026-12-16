#pragma once

// Inspecting and editing entities through meta (ARCHITECTURE.md §7.2, §17, roadmap M10.2): what
// the editor's Entities and Inspector panels are built on, GL- and ImGui-free so the unit tests
// cover it. Every registered component an entity has is read into prefab field values
// (prefab.hpp), edited one field at a time (the change applies at once, through the component's
// "emplace" meta function, so construction hooks see it), and written back out as prefab JSON
// that parsePrefab and applyPrefab read again.

#include "sim/scene/prefab.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/registry.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {

// How the inspector edits a field.
enum class FieldWidget : std::uint8_t {
    Bool,
    Int,
    Float,
    Text,
    Enum,   // a registered enum: one of enumValues
    Vec2,   // float × 2
    Vec3,   // float × 3
    IVec2,  // int × 2
    Colour, // RGBA8, written "#rrggbb" or "#aarrggbb"
    Asset,  // an asset id field, written as its path
    Other,  // not editable (shown as text)
};

struct InspectedField {
    std::string name;
    FieldWidget widget = FieldWidget::Other;
    FieldValue value; // as a prefab writes it; asset paths are virtual (from the VFS root)
    const EnumInfo* enumInfo = nullptr;
};

struct InspectedComponent {
    std::string type;
    std::vector<InspectedField> fields;
};

// One field of an instance of owner, read as the inspector shows it (the Database panel reads
// records with it too, M11.5).
InspectedField inspectField(const entt::meta_type& owner, const entt::meta_data& data,
                            const entt::meta_any& instance,
                            const assets::AssetManager* assets = nullptr);

// The entity's registered components, by registered name, with their fields in declaration
// order. Asset fields read their path from assets when given.
std::vector<InspectedComponent> inspect(const entt::registry& registry, entt::entity e,
                                        const assets::AssetManager* assets = nullptr);

// Sets one field of a component the entity has, from a prefab value (asset paths are virtual,
// or relative to ctx's base when given). False, with nothing changed, for an unknown component
// or field or a value that does not fit.
bool setField(entt::registry& registry, entt::entity e, std::string_view component,
              std::string_view field, const FieldValue& value, const PrefabContext& ctx = {});

// The entity as a prefab saved at `path`: every registered component but Transform,
// PreviousTransform, PersistentId and PendingDestroy, with asset paths relative to path.
Prefab prefabFromEntity(const entt::registry& registry, entt::entity e, std::string_view path,
                        const assets::AssetManager* assets = nullptr);
// The prefab as JSON in the format parsePrefab reads.
std::string prefabToJson(const Prefab& prefab);

// `to` relative to the folder of `from` (both virtual paths): "a/b/c.json", "a/d.png" → "../d.png".
std::string relativeTo(std::string_view from, std::string_view to);

// The editor's line for an entity: "#12 Hero" or "#12" without a Name.
std::string entityLabel(const entt::registry& registry, entt::entity e);
// The entity list's filter (§17): empty matches everything; otherwise every space-separated
// word must appear, case-insensitively, in the label or in the name of one of its components.
bool entityMatches(const entt::registry& registry, entt::entity e, std::string_view filter);

} // namespace obskur::scene
