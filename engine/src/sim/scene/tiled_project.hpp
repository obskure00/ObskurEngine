#pragma once

// The Tiled project the engine's reflection describes (ARCHITECTURE.md §13.1, roadmap M4.5): a
// `.tiled-project` file whose custom property types are generated from entt::meta, so component
// fields typed in Tiled always match the engine. Registered enums become string enums; every
// registered component becomes a class with its fields as members (defaults from a
// default-constructed value); glm vectors become the classes vec2, vec3 and ivec2 (x, y, z)
// and RGBA8 colours Tiled colours. Asset fields (markAssetField) are files.
//
// Tiled objects use these classes as properties named after the component; the map loader turns
// them into prefab overrides (scene/map_loader.hpp).

#include <functional>
#include <string>
#include <string_view>

namespace obskur::scene {

// The project as JSON text (deterministic: types sorted by name, ids in order). Call
// registerEngineTypes() (and register game types) first.
// include filters enums and components by name (all registered ones without it).
std::string tiledProjectJson(const std::function<bool(std::string_view)>& include = {});

} // namespace obskur::scene
