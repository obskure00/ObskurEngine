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
    Cutaway,
    Foliage,
    Exclude,
    Decal,
    Structure
};

struct Geometry {
    using Json = MapSession::Json;
    Brush brush = Brush::Height;
    int gid = 0;
    int structureRoot = 0;
    bool hideRoof = true, hideWalls = false;
    struct Piece {
        std::string prefab, role;
        glm::ivec2 a{}, b{};
        int parent = -1;
    };
    std::string kit = "chapel.json", prefabFolder = "prefabs";
    std::string layout = "wall+window+roof wall+ivy+roof arch wall+roof corner wall+ivy";
    bool rising = false;
    std::vector<Piece> joins[2];
    void previewWalls(const world::TiledMap& tiled, const assets::Vfs& files);
    bool plan(const MapDocument& doc, const assets::Vfs& files);
    bool stamp(MapSession& session, const assets::Vfs& files, int floor, glm::ivec2 cell);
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
