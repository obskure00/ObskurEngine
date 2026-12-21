#pragma once

#include "sim/world/tiled_map.hpp"

#include <string_view>

namespace obskur {
// Match the markers instantiateMap collects. An empty name selects the first.
inline bool isTravelSpawn(const world::MapObject& object, std::string_view name) {
    return object.layerClass == "Entities" && object.cls == "Spawn" &&
           (name.empty() || object.name == name);
}
} // namespace obskur
