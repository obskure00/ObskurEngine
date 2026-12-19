#pragma once

// From a parsed Tiled map to a running scene (ARCHITECTURE.md §13.1, roadmap M4.4): the terrain
// style the tiles' `style` properties describe, the tile images to pack, the Collision objects as
// static walls, and the Entities layer's objects spawned from prefabs. Headless: the engine adds
// the atlas (Engine::loadMap).
//
// Tile `style` property (on the tileset tile; several entries separated by spaces or commas):
//   top:<terrain>                          a top variant of terrain type <terrain> (in tile order)
//   southCliff:<left|middle|right|single>  a cliff face tile (CliffEdge); eastCliff likewise
//   ramp:<N|E|S|W>  stairs:<N|S>           ramp and stairs surfaces
//   rampSouthSide:<E|W>  rampEastSide:<N|S> the triangular face rows under sloped sides

#include "sim/assets/asset_manager.hpp"
#include "sim/assets/image.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/zones.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/terrain_walls.hpp"
#include "sim/world/tiled_map.hpp"

#include <entt/entity/registry.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {

class Scene;

// The terrain style and per-tile draw info (sizes, offsets, animations) of a map's tiles.
world::TerrainStyle terrainStyleOf(const world::TiledMap& tiled);

// The tiles that are drawn: style tiles, Ground, Decor and CliffFace cells, and the frames of
// their animations. Sorted, without duplicates.
std::vector<world::TileId> drawnTiles(const world::TiledMap& tiled,
                                      const world::TerrainStyle& style);

// A tile's pixels, cut from its tileset image. An animated tile gives its frames side by side
// (the layout the quad shader steps through, §10.4); frames of another size are dropped (logged).
assets::Image tileImage(const world::TiledMap& tiled, world::TileId id);

// The walls of Collision objects and per-tile collision shapes: every edge of a polygon (and of
// a polyline, open) with its z-span.
std::vector<world::WallSegment> colliderWalls(std::span<const world::Collider> colliders);

// The group static walls of a map go into (PhysicsWorld::setStaticSegments).
inline constexpr std::uint32_t kMapColliderGroup = 1;

// A hash of the map's virtual path, the map part of its objects' PersistentIds.
std::uint32_t mapIdOf(std::string_view path);

// A Tiled object's properties as component overrides: a class property whose type names a
// component (members are fields; members that are classes of x, y, z, w become vectors), or a
// property named "Component.field". Others (RPG properties, `z`) are left out.
std::vector<PrefabComponent> propertyOverrides(const world::Properties& props,
                                               std::string_view base);

// The Zones layers' objects as zones (§10.5, M8.8, sim/scene/zones.hpp): rectangles, ellipses
// (as 24-gons) and polygons; `priority`, `fade`, an `environment` preset (relative to the map,
// read through vfs; its cycle is dropped) and Environment fields by name. Zones whose overrides
// do not parse are left out (logged).
std::vector<Zone> mapZones(const world::TiledMap& tiled, const assets::Vfs* vfs);

// Object classes that are stored on the map for later milestones and never spawned (§13.1).
// Spawners spawn (from M13.4) like any class, through the stock prefab Spawner.json.
bool isStoredOnlyClass(std::string_view cls);

struct MapSpawnDesc {
    assets::AssetManager* assets = nullptr; // loads prefabs and their assets
    // Where prefabs are looked up by class: <prefabFolder>/<class>.json (a virtual path).
    std::string prefabFolder = "prefabs";
    std::uint32_t terrainSeed = 0;
};

// A named place to put the player (Tiled objects of class Spawn in an Entities layer, §13.1):
// a level entered through a door starts the player at the door's spawn point.
struct SpawnPoint {
    std::string name;
    glm::vec3 pos{0.0f, 0.0f, 0.0f}; // z on the ground of its floor unless the object sets z
    // A fast-travel location (§15.10, M13.5): the `location` property, a display name (a
    // string key). Empty: not a location. Coming near it discovers it.
    std::string location;
};

// A map transition trigger (class Warp in an Entities layer, §13.1, §15.10, M13.5): an area
// that sends the party to targetSpawn on targetMap when the player walks into it.
struct Warp {
    std::uint32_t object = 0; // the Tiled object id
    std::string name;
    std::vector<glm::vec2> polygon; // world xy (rectangles and polygons; a point is a cell)
    float z = 0.0f;                 // the ground under it; the player must be within reach
    int floor = 0;
    std::string targetMap;   // a virtual path (Tiled's, relative to the map, resolved)
    std::string targetSpawn; // a Spawn on the target map; empty: the map's first spawn
    std::string transition;  // fade (default), dither, dissolve or none
};
// Whether p (world) stands in the warp: inside its polygon and within reach of its ground.
bool insideWarp(const Warp& warp, glm::vec3 p);

// Map metadata for the RPG layer (§15.10, M13.5), from the map's properties: `displayName` (a
// string key), `music`, `ambience`, `indoor` and `encounters` (an encounter record id).
struct MapInfo {
    std::string displayName;
    std::string music;
    std::string ambience;
    bool indoor = false;
    std::string encounters;
};
MapInfo mapInfoOf(const world::TiledMap& tiled);

// What a map's instantiation keeps alive and made.
struct MapInstance {
    std::vector<SpawnPoint> spawns;                // in map order
    // The spawn point with this name (the first if several share it), or null.
    const SpawnPoint* spawn(std::string_view name) const {
        for (const SpawnPoint& s : spawns) {
            if (s.name == name) return &s;
        }
        return nullptr;
    }
    std::vector<Warp> warps;                // in map order
    MapInfo info;
    std::vector<assets::AnyHandle> handles; // prefabs and their assets
    std::vector<entt::entity> entities;     // spawned from the Entities layers, in map order
    std::size_t walls = 0;                  // static wall segments added
};

// Spawns the Entities layers' objects (a prefab per class, properties as overrides, a
// PersistentId, z from the `z` property or the ground of the object's floor) and adds the
// colliders' walls. The scene's map must be set first (Engine::setTerrain or Scene::setMap).
MapInstance instantiateMap(Scene& scene, const world::TiledMap& tiled,
                           std::span<const world::Collider> colliders, const MapSpawnDesc& desc);

} // namespace obskur::scene
