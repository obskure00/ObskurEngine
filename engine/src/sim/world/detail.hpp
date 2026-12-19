#pragma once

#include "sim/world/tiled_map.hpp"

#include <cmath>
#include <optional>

namespace obskur::world {

// A named GroundCover layer doubles as a reusable brush on that floor.
struct Biome {
    std::string name;
    std::string set;
    float density = 3;
    int clusterSize = 4; // lattice spacing in cells, zero for uniform scatter

    bool valid() const {
        return !name.empty() && set.ends_with(".tsj") && density > 0 && density <= 32 &&
               clusterSize >= 0 && clusterSize <= 32;
    }
};

inline std::optional<Biome> readBiome(const Properties& props) {
    const auto* density = findProperty(props, "density");
    const auto* size = findProperty(props, "clusterSize");
    if (!size || size->type != "int" || !(size->number >= 0 && size->number <= 32) ||
        size->number != std::floor(size->number) || !density ||
        (density->type != "float" && density->type != "int") ||
        !(density->number > 0 && density->number <= 32))
        return std::nullopt;
    Biome brush{propertyText(props, "biomeBrush"), propertyText(props, "set"),
                static_cast<float>(density->number), static_cast<int>(size->number)};
    if (!brush.valid()) return std::nullopt;
    return brush;
}

inline std::uint32_t coverSeed(const TiledMap& tiled) {
    const auto value = propertyNumber(tiled.properties, "coverSeed");
    return value >= 0 && value <= 4294967295.0 ? static_cast<std::uint32_t>(value) : 0u;
}
} // namespace obskur::world
