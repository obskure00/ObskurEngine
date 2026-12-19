#pragma once

#include "editor/world_workspace.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "sim/world/detail.hpp"

namespace obskur::editor {
enum class Brush {
    Height,
    Ground,
    SouthCliff,
    EastCliff,
    Collision,
    BlockEast,
    BlockSouth,
    Zone,
    Light,
    Spawn,
    Warp,
    Foliage,
    Exclude,
    Decal
};

struct Geometry {
    using Json = MapSession::Json;
    Brush brush = Brush::Height;
    int gid = 0;
    world::Biome biome;
    std::map<std::pair<int, std::string>, world::Biome> brushes;
    std::string name, targetMap, targetSpawn;
    int bottom = 0, top = 32;
    float exposure = 0, radius = 48, intensity = 1;
    glm::ivec2 size{1, 1};
    glm::ivec2 from{}, to{};
    bool showRoute = false, replaceSelected = false;
    float zoom = 30;
    std::optional<world::BuiltMap> preview;
    rpg::NavGrid grid;
    std::optional<rpg::NavPath> route;
    std::map<int, std::string> palette;
    std::string source;

    bool refresh(const MapDocument& doc, const assets::Vfs& files);
    bool apply(MapSession& session, const assets::Vfs& files, int floor, glm::ivec2 cell,
               int replace = 0);
    void path(int floor);
};
void geometryPanel(WorldWorkspace& w, const WorldView& view);
} // namespace obskur::editor
