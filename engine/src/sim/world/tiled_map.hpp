#pragma once

// Tiled maps (ARCHITECTURE.md §13.1, roadmap M4.4): isometric `.tmj` maps with `.tsj` (or
// embedded) tilesets, read into a headless description that a scene instantiates
// (scene/map_loader.hpp). Tiled's JSON is parsed here and nowhere else.
//
// Conventions (§13.1): the map is isometric with tilewidth = 2T and tileheight = T. Layers are
// told apart by their class:
//   Height      tiles from a tileset whose tiles carry `level` (0–254, or `hole`), `shape`
//               (full, rampN, …) and optionally `terrain`: this is the height grid;
//   Ground      visual top tiles, drawn on the cell's surface instead of the terrain's own top;
//   Decor       extra tiles on the cell (`surface` flat/south/east/billboard, `zOffset`);
//   CliffFace   hand-painted cliff tiles (`face` south/east) that replace the generated ones;
//   GroundCover density painting for scattered tufts: `set` (a .tsj tileset of items),
//               `density` (items per cell, 3); a painted tile's own `density` scales it;
//   Entities    objects whose class names a prefab, plus the RPG classes (Warp, Spawn, …);
//   Collision   polygons, rectangles and ellipses with `zBottom` and `zTop`;
//   Segment     polylines for segment props (M4.6);
//   Zones       environment overrides (scene/zones.hpp, M8.8); Lights: point lights (M5.4).
// Every layer may carry `floor` (default 0). Object positions are converted from Tiled's
// isometric pixel units (tileheight per cell along both axes) to world units (T per cell).

#include "sim/assets/asset_manager.hpp"
#include "sim/assets/image.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::world {

// A custom property (Tiled's types: string, int, float, bool, color, file, object, class).
// Numbers are kept as double; colours as "#aarrggbb" text; class members as nested properties.
struct Property {
    std::string name;
    std::string type;         // Tiled's type name
    std::string propertyType; // a custom type's name (classes and enums), else empty
    std::string text;         // string, color, file, and enum values written as text
    double number = 0.0;      // int, float, object (its id), and enum values stored as numbers
    bool flag = false;        // bool
    std::vector<Property> members; // class
};
using Properties = std::vector<Property>;

const Property* findProperty(const Properties& props, std::string_view name);
// Typed reads with a default when the property is missing or of another kind.
std::string propertyText(const Properties& props, std::string_view name, std::string_view def = {});
double propertyNumber(const Properties& props, std::string_view name, double def = 0.0);
bool propertyFlag(const Properties& props, std::string_view name, bool def = false);

// One frame of a tile animation.
struct TileFrame {
    TileId tile = kNoTile;
    int durationMs = 100;
};

enum class ShapeKind : std::uint8_t { Rectangle, Ellipse, Point, Polygon, Polyline, Tile };

// A collision shape of a tile (Tiled's tile collision editor), in the tile image's pixels.
struct TileShape {
    ShapeKind kind = ShapeKind::Rectangle;
    glm::vec2 pos{0.0f, 0.0f};
    glm::vec2 size{0.0f, 0.0f};
    std::vector<glm::vec2> points; // polygon / polyline, relative to pos
    Properties properties;
};

// One tile of a tileset, numbered by the map's TileIds (gid − 1 of a plain map; see TiledMap).
struct TileInfo {
    std::string image; // the image it is cut from, relative to the map (TiledMap::images)
    glm::ivec2 pos{0, 0};  // its rectangle in that image
    glm::ivec2 size{0, 0};
    glm::ivec2 offset{0, 0}; // the tileset's drawing offset
    std::string tileset; // the tileset's name
    std::string cls;     // the tile's class
    Properties properties;
    std::vector<TileShape> collision;
    std::vector<TileFrame> animation;
};

// A Tiled object, converted to world units: pos is the world point of the object's origin
// (for a tile object, its bottom-centre: the foot point), z the ground height property or 0.
struct MapObject {
    std::uint32_t id = 0; // the Tiled object id: the persistent id within the map (§7.5)
    std::string name;
    std::string cls; // the object's class (Tiled 1.9+; "type" before)
    ShapeKind shape = ShapeKind::Rectangle;
    glm::vec3 pos{0.0f, 0.0f, 0.0f};
    bool hasZ = false;               // z came from a `z` property, not the default
    glm::vec2 size{0.0f, 0.0f};      // rectangles and ellipses, in world units along x and y
    std::vector<glm::vec2> points;   // polygons and polylines, world xy, absolute
    float rotation = 0.0f;           // degrees, as Tiled stores it
    TileId tile = kNoTile;           // tile objects
    bool flipX = false;
    bool visible = true;
    int floor = 0;
    std::string layer;      // the object layer's name
    std::string layerClass; // and class
    Properties properties;
};

struct TileLayer {
    std::string name;
    std::string cls;
    int floor = 0;
    DecorSurface surface = DecorSurface::Flat;
    float zOffset = 0.0f;
    Properties properties;
    std::vector<TileId> cells;            // row-major, kNoTile where empty
    std::vector<std::uint8_t> flips;      // per cell: bit 0 horizontal, bit 1 vertical
};

// A collision polygon (closed) or polyline with a z-span, in world xy.
struct Collider {
    std::uint32_t objectId = 0; // 0 for per-tile collision
    std::vector<glm::vec2> points;
    bool closed = true;
    float zBottom = 0.0f;
    float zTop = 0.0f;
};

// A ground-cover set (M8.3): a tileset named by a GroundCover layer's `set`, whose tiles
// [first, end) are the items (properties `weight`, `sway`, `bend`).
struct CoverSetRef {
    std::string path; // the set's virtual path
    TileId first = kNoTile;
    TileId end = kNoTile;
};

struct TiledMap {
    std::string path; // the map's virtual path
    glm::ivec2 size{0, 0};
    int tileSize = 16;    // T = tileheight
    int levelHeight = 16; // L, the map property `levelHeight`
    int floors = 1;
    Properties properties;

    std::vector<TileInfo> tiles; // TileId → tile; ids follow the tilesets in firstgid order
    // The tileset images the tiles are cut from, decoded (virtual path, image).
    std::vector<std::pair<std::string, assets::Image>> images;

    std::vector<TileLayer> tileLayers; // every tile layer, in map order
    std::vector<MapObject> objects;    // every object, in map order
    std::vector<Collider> colliders;   // Collision objects (per-tile collision comes at load)
    std::vector<CoverSetRef> coverSets; // ground-cover sets, in the order layers name them

    // The layers of a class, in map order.
    std::vector<const TileLayer*> layers(std::string_view cls) const;
    // The objects of an object-layer class, in map order.
    std::vector<const MapObject*> objectsIn(std::string_view layerClass) const;
    const MapObject* object(std::uint32_t id) const;
};

// Parses a map. readFile reads a file by a path relative to the map (external tilesets and their
// images) and returns nullopt when it is missing; images are decoded too. nullopt (logged) for
// a map this cannot read (not isometric, infinite, compressed layer data, ...).
template <class ReadFile>
std::optional<TiledMap> parseTiledMap(std::string_view json, std::string_view path,
                                      ReadFile&& readFile);

// Converts Tiled's isometric pixel coordinates (tileheight per cell along both map axes) to world
// xy: scaled by T / tileheight (= 1 with the convention tileheight = T).
glm::vec2 tiledToWorld(glm::vec2 tiled, int tileHeight, int tileSize);

// The height grid, ground tiles, decor, cliff overrides and per-tile collision of a parsed map:
// a TileMap ready for setTerrain, and the colliders of Collision objects and tile shapes.
struct BuiltMap {
    TileMap map;
    std::vector<Collider> colliders;
};
BuiltMap buildTileMap(const TiledMap& tiled);

// The virtual path of a GroundCover layer's `set` (relative to the map), or empty.
std::string coverSetPath(const TiledMap& tiled, const TileLayer& layer);

namespace detail {
std::optional<TiledMap> parseTiledMapImpl(
    std::string_view json, std::string_view path,
    const std::function<std::optional<std::vector<std::uint8_t>>(std::string_view)>& readFile);
}

template <class ReadFile>
std::optional<TiledMap> parseTiledMap(std::string_view json, std::string_view path,
                                      ReadFile&& readFile) {
    return detail::parseTiledMapImpl(json, path, readFile);
}

} // namespace obskur::world

namespace obskur::assets {
// Maps load from their .tmj path; external tilesets and tileset images are dependencies. The
// placeholder is an empty 1×1 map.
template <>
struct AssetTraits<world::TiledMap> {
    static constexpr const char* kName = "Tiled map";
    static std::optional<world::TiledMap> decode(LoadContext& ctx);
    static world::TiledMap placeholder();
};
} // namespace obskur::assets
