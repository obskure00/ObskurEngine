#include "sim/world/tiled_map.hpp"

#include "core/det_math.hpp"
#include "core/log.hpp"
#include "core/rng.hpp"
#include "sim/world/detail.hpp"
#include "sim/world/terrain_geometry.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <numbers>
#include <unordered_map>

namespace obskur::world {
namespace {

using nlohmann::json;

constexpr std::uint32_t kGidFlipX = 0x80000000u;
constexpr std::uint32_t kGidFlipY = 0x40000000u;
constexpr std::uint32_t kGidFlags = 0xF0000000u; // flips, diagonal flip, hexagonal rotation
// The firstgid of tilesets no layer can reference by gid (ground-cover sets, M8.3).
constexpr std::uint32_t kNoGid = 0xFFFFFFFFu;

std::string str(const json& j, const char* key, std::string_view def = {}) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(def);
}

double num(const json& j, const char* key, double def = 0.0) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : def;
}

int integer(const json& j, const char* key, int def = 0) {
    return static_cast<int>(std::lround(num(j, key, def)));
}

bool flag(const json& j, const char* key, bool def = false) {
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() ? it->get<bool>() : def;
}

// Tiled 1.9 renamed "type" to "class"; maps keep "class" for layers and tiles, objects may use
// either.
std::string classOf(const json& j) {
    std::string c = str(j, "class");
    if (c.empty()) c = str(j, "type");
    return c;
}

Properties readProperties(const json& j);

Property readProperty(const json& p) {
    Property prop;
    prop.name = str(p, "name");
    prop.type = str(p, "type", "string");
    prop.propertyType = str(p, "propertytype");
    const auto it = p.find("value");
    if (it == p.end()) return prop;
    const json& v = *it;
    if (v.is_boolean()) {
        prop.flag = v.get<bool>();
        prop.number = prop.flag ? 1.0 : 0.0;
    } else if (v.is_number()) {
        prop.number = v.get<double>();
    } else if (v.is_string()) {
        prop.text = v.get<std::string>();
    } else if (v.is_object()) {
        // A class value: { member: value } (members of nested classes are objects again).
        for (auto m = v.begin(); m != v.end(); ++m) {
            json member = {{"name", m.key()}, {"value", m.value()}};
            if (m.value().is_boolean())
                member["type"] = "bool";
            else if (m.value().is_number_integer())
                member["type"] = "int";
            else if (m.value().is_number())
                member["type"] = "float";
            else if (m.value().is_object())
                member["type"] = "class";
            prop.members.push_back(readProperty(member));
        }
    }
    return prop;
}

Properties readProperties(const json& j) {
    Properties out;
    const auto it = j.find("properties");
    if (it == j.end() || !it->is_array()) return out;
    for (const json& p : *it) out.push_back(readProperty(p));
    return out;
}

std::vector<glm::vec2> readPoints(const json& j, const char* key) {
    std::vector<glm::vec2> out;
    const auto it = j.find(key);
    if (it == j.end() || !it->is_array()) return out;
    for (const json& p : *it) out.push_back({float(num(p, "x")), float(num(p, "y"))});
    return out;
}

TileShape readTileShape(const json& o) {
    TileShape s;
    s.pos = {float(num(o, "x")), float(num(o, "y"))};
    s.size = {float(num(o, "width")), float(num(o, "height"))};
    s.properties = readProperties(o);
    if (o.contains("polygon")) {
        s.kind = ShapeKind::Polygon;
        s.points = readPoints(o, "polygon");
    } else if (o.contains("polyline")) {
        s.kind = ShapeKind::Polyline;
        s.points = readPoints(o, "polyline");
    } else if (flag(o, "ellipse")) {
        s.kind = ShapeKind::Ellipse;
    } else if (flag(o, "point")) {
        s.kind = ShapeKind::Point;
    }
    return s;
}

// A tileset's place in the map's TileId numbering.
struct TilesetRange {
    std::uint32_t firstGid = 1;
    TileId base = 0;      // the TileId of local id 0 (grid tilesets)
    int count = 0;
    std::unordered_map<int, TileId> collection; // local id → TileId (image collections)
};

using ReadFn = std::function<std::optional<std::vector<std::uint8_t>>(std::string_view)>;

class Parser {
public:
    Parser(std::string_view path, const ReadFn& read) : path_(path), read_(read) {}

    std::optional<TiledMap> run(std::string_view text);

private:
    bool readTileset(const json& ts, std::uint32_t firstGid, const std::string& folder);
    std::optional<TileId> tileOf(std::uint32_t gid) const;
    bool readLayers(const json& layers);
    bool readTileLayer(const json& l);
    void readObjectLayer(const json& l);
    bool loadImage(const std::string& relative);
    void fail(std::string_view why) { log::error("{}: {}", path_, why); }

    std::string path_;
    const ReadFn& read_;
    TiledMap map_;
    int tileHeight_ = 16;
    std::vector<TilesetRange> ranges_;
};

std::string joinFolder(const std::string& folder, const std::string& file) {
    if (folder.empty() || file.empty() || file.front() == '/') return file;
    return folder + "/" + file;
}

std::string folderOf(const std::string& path) {
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::optional<TiledMap> Parser::run(std::string_view text) {
    const json doc = json::parse(text.begin(), text.end(), nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        fail("not JSON");
        return std::nullopt;
    }
    if (str(doc, "type", "map") != "map") {
        fail("not a Tiled map");
        return std::nullopt;
    }
    if (str(doc, "orientation") != "isometric") {
        fail("the map must use isometric orientation (§13.1)");
        return std::nullopt;
    }
    if (flag(doc, "infinite")) {
        fail("infinite maps are not supported");
        return std::nullopt;
    }
    const int tw = integer(doc, "tilewidth");
    tileHeight_ = integer(doc, "tileheight");
    if (tileHeight_ <= 0 || tw != 2 * tileHeight_) {
        fail("tilewidth must be twice tileheight (2:1 isometric, §4.2)");
        return std::nullopt;
    }
    map_.path = path_;
    map_.size = {integer(doc, "width"), integer(doc, "height")};
    if (map_.size.x <= 0 || map_.size.y <= 0) {
        fail("the map has no cells");
        return std::nullopt;
    }
    map_.tileSize = tileHeight_;
    map_.properties = readProperties(doc);
    map_.levelHeight = static_cast<int>(propertyNumber(map_.properties, "levelHeight", 16.0));

    if (const auto it = doc.find("tilesets"); it != doc.end() && it->is_array()) {
        std::vector<const json*> sets;
        for (const json& ts : *it) sets.push_back(&ts);
        std::stable_sort(sets.begin(), sets.end(), [](const json* a, const json* b) {
            return num(*a, "firstgid", 1) < num(*b, "firstgid", 1);
        });
        for (const json* ts : sets) {
            const auto firstGid = static_cast<std::uint32_t>(num(*ts, "firstgid", 1));
            const std::string source = str(*ts, "source");
            if (source.empty()) {
                if (!readTileset(*ts, firstGid, {})) return std::nullopt;
                continue;
            }
            const auto bytes = read_(source);
            if (!bytes) {
                fail("cannot read tileset " + source);
                return std::nullopt;
            }
            const json ext = json::parse(bytes->begin(), bytes->end(), nullptr, false);
            if (ext.is_discarded() || !ext.is_object()) {
                fail("tileset " + source + " is not JSON (save tilesets as .tsj)");
                return std::nullopt;
            }
            if (!readTileset(ext, firstGid, folderOf(source))) return std::nullopt;
        }
    }

    if (const auto it = doc.find("layers"); it != doc.end() && it->is_array()) {
        if (!readLayers(*it)) return std::nullopt;
    }
    // Ground-cover sets (M8.3): each GroundCover layer's `set` is a tileset file whose tiles are
    // the items. They join the tile list after the map's own tilesets, outside the gid range.
    for (const TileLayer& l : map_.tileLayers) {
        if (l.cls != "GroundCover") continue;
        const std::string file = propertyText(l.properties, "set");
        if (file.empty()) {
            log::warn("{}: GroundCover layer {} has no set", path_, l.name);
            continue;
        }
        const std::string full = coverSetPath(map_, l);
        bool known = false;
        for (const CoverSetRef& c : map_.coverSets) known = known || c.path == full;
        if (known) continue;
        const auto bytes = read_(file);
        if (!bytes) {
            log::warn("{}: cannot read ground-cover set {}", path_, file);
            continue;
        }
        const json ts = json::parse(bytes->begin(), bytes->end(), nullptr, false);
        if (ts.is_discarded() || !ts.is_object()) {
            log::warn("{}: ground-cover set {} is not a JSON tileset (.tsj)", path_, file);
            continue;
        }
        const auto first = static_cast<TileId>(map_.tiles.size());
        if (!readTileset(ts, kNoGid, folderOf(file))) return std::nullopt;
        map_.coverSets.push_back(
            {.path = full, .first = first, .end = static_cast<TileId>(map_.tiles.size())});
    }
    for (const TileLayer& l : map_.tileLayers) map_.floors = std::max(map_.floors, l.floor + 1);
    for (const MapObject& o : map_.objects) map_.floors = std::max(map_.floors, o.floor + 1);
    return std::move(map_);
}

bool Parser::loadImage(const std::string& relative) {
    for (const auto& [name, image] : map_.images) {
        if (name == relative) return true;
    }
    const auto bytes = read_(relative);
    if (!bytes) {
        fail("cannot read tileset image " + relative);
        return false;
    }
    auto image = assets::decodePng(*bytes, relative);
    if (!image) return false;
    map_.images.emplace_back(relative, std::move(*image));
    return true;
}

bool Parser::readTileset(const json& ts, std::uint32_t firstGid, const std::string& folder) {
    TilesetRange range;
    range.firstGid = firstGid;
    range.base = static_cast<TileId>(map_.tiles.size());
    const std::string name = str(ts, "name");
    glm::ivec2 offset{0, 0};
    if (const auto it = ts.find("tileoffset"); it != ts.end() && it->is_object()) {
        offset = {integer(*it, "x"), integer(*it, "y")};
    }
    const glm::ivec2 tileSize{integer(ts, "tilewidth"), integer(ts, "tileheight")};
    const std::string image = str(ts, "image");
    const int count = integer(ts, "tilecount");

    // Per-tile data by local id.
    std::map<int, const json*> tileData;
    if (const auto it = ts.find("tiles"); it != ts.end() && it->is_array()) {
        for (const json& t : *it) tileData[integer(t, "id")] = &t;
    }

    const auto fillTile = [&](TileInfo& info, const json* t) {
        info.tileset = name;
        info.offset = offset;
        if (t == nullptr) return;
        info.cls = classOf(*t);
        info.properties = readProperties(*t);
        if (const auto og = t->find("objectgroup"); og != t->end() && og->is_object()) {
            if (const auto objs = og->find("objects"); objs != og->end() && objs->is_array()) {
                for (const json& o : *objs) info.collision.push_back(readTileShape(o));
            }
        }
    };

    if (!image.empty()) {
        // A grid of tiles cut from one image.
        const std::string rel = joinFolder(folder, image);
        if (!loadImage(rel)) return false;
        const int columns = std::max(1, integer(ts, "columns", 1));
        const int margin = integer(ts, "margin");
        const int spacing = integer(ts, "spacing");
        if (tileSize.x <= 0 || tileSize.y <= 0 || count <= 0) {
            fail("tileset " + name + " has no tiles");
            return false;
        }
        for (int i = 0; i < count; ++i) {
            TileInfo info;
            info.image = rel;
            info.pos = {margin + (i % columns) * (tileSize.x + spacing),
                        margin + (i / columns) * (tileSize.y + spacing)};
            info.size = tileSize;
            const auto it = tileData.find(i);
            fillTile(info, it == tileData.end() ? nullptr : it->second);
            map_.tiles.push_back(std::move(info));
        }
        range.count = count;
    } else {
        // An image collection: one image per tile, local ids possibly sparse.
        for (const auto& [id, t] : tileData) {
            const std::string img = str(*t, "image");
            if (img.empty()) continue;
            const std::string rel = joinFolder(folder, img);
            if (!loadImage(rel)) return false;
            TileInfo info;
            info.image = rel;
            info.pos = {integer(*t, "x"), integer(*t, "y")};
            int w = integer(*t, "width", integer(*t, "imagewidth"));
            int h = integer(*t, "height", integer(*t, "imageheight"));
            for (const auto& [n, im] : map_.images) {
                if (n == rel) {
                    if (w <= 0) w = im.width;
                    if (h <= 0) h = im.height;
                }
            }
            info.size = {w, h};
            fillTile(info, t);
            range.collection[id] = static_cast<TileId>(map_.tiles.size());
            map_.tiles.push_back(std::move(info));
        }
        range.count = 0;
    }
    if (map_.tiles.size() >= kNoTile) {
        fail("too many tiles");
        return false;
    }
    ranges_.push_back(std::move(range));

    // Animations, now that every local id of this tileset has its TileId.
    for (const auto& [id, t] : tileData) {
        const auto anim = t->find("animation");
        if (anim == t->end() || !anim->is_array()) continue;
        const TilesetRange& r = ranges_.back();
        const auto local = [&](int lid) -> TileId {
            if (r.count > 0) return lid >= 0 && lid < r.count ? TileId(r.base + lid) : kNoTile;
            const auto f = r.collection.find(lid);
            return f == r.collection.end() ? kNoTile : f->second;
        };
        const TileId self = local(id);
        if (self == kNoTile) continue;
        for (const json& f : *anim) {
            map_.tiles[self].animation.push_back(
                {local(integer(f, "tileid")), std::max(1, integer(f, "duration", 100))});
        }
    }
    return true;
}

std::optional<TileId> Parser::tileOf(std::uint32_t gid) const {
    gid &= ~kGidFlags;
    if (gid == 0) return kNoTile;
    const TilesetRange* best = nullptr;
    for (const TilesetRange& r : ranges_) {
        if (r.firstGid <= gid) best = &r;
    }
    if (best == nullptr) return std::nullopt;
    const auto local = static_cast<int>(gid - best->firstGid);
    if (best->count > 0) {
        if (local >= best->count) return std::nullopt;
        return static_cast<TileId>(best->base + local);
    }
    const auto it = best->collection.find(local);
    if (it == best->collection.end()) return std::nullopt;
    return it->second;
}

bool Parser::readLayers(const json& layers) {
    for (const json& l : layers) {
        const std::string type = str(l, "type");
        if (type == "group") {
            if (const auto it = l.find("layers"); it != l.end() && it->is_array()) {
                if (!readLayers(*it)) return false;
            }
        } else if (type == "tilelayer") {
            if (!readTileLayer(l)) return false;
        } else if (type == "objectgroup") {
            readObjectLayer(l);
        }
    }
    return true;
}

bool Parser::readTileLayer(const json& l) {
    TileLayer layer;
    layer.name = str(l, "name");
    layer.cls = classOf(l);
    if (layer.cls.empty()) layer.cls = layer.name; // a layer named "Height" works too
    layer.properties = readProperties(l);
    layer.floor = static_cast<int>(propertyNumber(layer.properties, "floor", 0));
    layer.zOffset = static_cast<float>(propertyNumber(layer.properties, "zOffset", 0));
    const std::string surface = propertyText(layer.properties, "surface", "flat");
    layer.surface = surface == "south"       ? DecorSurface::South
                    : surface == "east"      ? DecorSurface::East
                    : surface == "billboard" ? DecorSurface::Billboard
                                             : DecorSurface::Flat;
    if (str(l, "encoding", "csv") != "csv" || !l.contains("data") || !l["data"].is_array()) {
        fail("layer " + layer.name + ": save tile layer data as CSV (an array)");
        return false;
    }
    const json& data = l["data"];
    const std::size_t cells = static_cast<std::size_t>(map_.size.x) * std::size_t(map_.size.y);
    if (data.size() != cells) {
        fail("layer " + layer.name + " does not cover the map");
        return false;
    }
    layer.cells.resize(cells, kNoTile);
    layer.flips.resize(cells, 0);
    for (std::size_t i = 0; i < cells; ++i) {
        const auto gid = data[i].get<std::uint32_t>();
        const auto tile = tileOf(gid);
        if (!tile) {
            fail("layer " + layer.name + " uses a tile no tileset has");
            return false;
        }
        layer.cells[i] = *tile;
        layer.flips[i] =
            static_cast<std::uint8_t>(((gid & kGidFlipX) ? 1 : 0) | ((gid & kGidFlipY) ? 2 : 0));
    }
    map_.tileLayers.push_back(std::move(layer));
    return true;
}

void Parser::readObjectLayer(const json& l) {
    const std::string layerName = str(l, "name");
    std::string layerClass = classOf(l);
    if (layerClass.empty()) layerClass = layerName;
    const Properties layerProps = readProperties(l);
    const int floor = static_cast<int>(propertyNumber(layerProps, "floor", 0));
    const auto it = l.find("objects");
    if (it == l.end() || !it->is_array()) return;
    const int T = map_.tileSize;
    for (const json& o : *it) {
        MapObject obj;
        obj.id = static_cast<std::uint32_t>(num(o, "id"));
        obj.name = str(o, "name");
        obj.cls = classOf(o);
        obj.layer = layerName;
        obj.layerClass = layerClass;
        obj.floor = floor;
        obj.visible = flag(o, "visible", true);
        obj.rotation = float(num(o, "rotation"));
        obj.properties = readProperties(o);
        const glm::vec2 xy = tiledToWorld({float(num(o, "x")), float(num(o, "y"))}, tileHeight_, T);
        obj.pos = {xy, 0.0f};
        if (const Property* z = findProperty(obj.properties, "z")) {
            obj.pos.z = float(z->number);
            obj.hasZ = true;
        }
        obj.size = tiledToWorld({float(num(o, "width")), float(num(o, "height"))}, tileHeight_, T);
        if (o.contains("gid")) {
            const auto gid = static_cast<std::uint32_t>(num(o, "gid"));
            obj.shape = ShapeKind::Tile;
            obj.tile = tileOf(gid).value_or(kNoTile);
            obj.flipX = (gid & kGidFlipX) != 0;
            // A tile object's class defaults to its tile's class (Tiled does the same).
            if (obj.cls.empty() && obj.tile != kNoTile) obj.cls = map_.tiles[obj.tile].cls;
        } else if (o.contains("polygon") || o.contains("polyline")) {
            const bool polygon = o.contains("polygon");
            obj.shape = polygon ? ShapeKind::Polygon : ShapeKind::Polyline;
            for (const glm::vec2 p : readPoints(o, polygon ? "polygon" : "polyline")) {
                obj.points.push_back(xy + tiledToWorld(p, tileHeight_, T));
            }
        } else if (flag(o, "ellipse")) {
            obj.shape = ShapeKind::Ellipse;
        } else if (flag(o, "point")) {
            obj.shape = ShapeKind::Point;
        }

        if (layerClass == "Collision") {
            Collider c;
            c.objectId = obj.id;
            c.zBottom = static_cast<float>(propertyNumber(obj.properties, "zBottom", 0));
            c.zTop = static_cast<float>(
                propertyNumber(obj.properties, "zTop", double(c.zBottom) + map_.levelHeight));
            switch (obj.shape) {
            case ShapeKind::Rectangle:
                c.points = {xy, xy + glm::vec2(obj.size.x, 0), xy + obj.size,
                            xy + glm::vec2(0, obj.size.y)};
                break;
            case ShapeKind::Ellipse:
                for (int i = 0; i < 16; ++i) {
                    // det:: maths: the points become colliders, which must match on every
                    // platform (§3 invariant 5).
                    float sn = 0.0f, cs = 0.0f;
                    det::sincos(float(i) * det::kTwoPi / 16.0f, sn, cs);
                    c.points.push_back(xy + obj.size * 0.5f + obj.size * 0.5f * glm::vec2(cs, sn));
                }
                break;
            case ShapeKind::Polygon:
            case ShapeKind::Polyline:
                c.points = obj.points;
                c.closed = obj.shape == ShapeKind::Polygon;
                break;
            default:
                break;
            }
            if (c.points.size() >= 2) map_.colliders.push_back(std::move(c));
        }
        map_.objects.push_back(std::move(obj));
    }
}

} // namespace

const Property* findProperty(const Properties& props, std::string_view name) {
    for (const Property& p : props) {
        if (p.name == name) return &p;
    }
    return nullptr;
}

std::string propertyText(const Properties& props, std::string_view name, std::string_view def) {
    const Property* p = findProperty(props, name);
    return p && !p->text.empty() ? p->text : std::string(def);
}

double propertyNumber(const Properties& props, std::string_view name, double def) {
    const Property* p = findProperty(props, name);
    if (p == nullptr || !p->text.empty() || p->type == "class") return def;
    return p->number;
}

bool propertyFlag(const Properties& props, std::string_view name, bool def) {
    const Property* p = findProperty(props, name);
    return p && p->type == "bool" ? p->flag : def;
}

glm::vec2 tiledToWorld(glm::vec2 tiled, int tileHeight, int tileSize) {
    return tiled * (float(tileSize) / float(tileHeight));
}

std::vector<const TileLayer*> TiledMap::layers(std::string_view cls) const {
    std::vector<const TileLayer*> out;
    for (const TileLayer& l : tileLayers) {
        if (l.cls == cls) out.push_back(&l);
    }
    return out;
}

std::vector<const MapObject*> TiledMap::objectsIn(std::string_view layerClass) const {
    std::vector<const MapObject*> out;
    for (const MapObject& o : objects) {
        if (o.layerClass == layerClass) out.push_back(&o);
    }
    return out;
}

const MapObject* TiledMap::object(std::uint32_t id) const {
    for (const MapObject& o : objects) {
        if (o.id == id) return &o;
    }
    return nullptr;
}

namespace detail {
std::optional<TiledMap> parseTiledMapImpl(std::string_view text, std::string_view path,
                                          const ReadFn& readFile) {
    Parser parser(path, readFile);
    return parser.run(text);
}
} // namespace detail

namespace {

std::optional<CellShape> shapeFromName(std::string_view name) {
    static const std::pair<std::string_view, CellShape> kNames[] = {
        {"full", CellShape::Full},       {"rampN", CellShape::RampN},
        {"rampE", CellShape::RampE},     {"rampS", CellShape::RampS},
        {"rampW", CellShape::RampW},     {"stairsN", CellShape::StairsN},
        {"stairsS", CellShape::StairsS}, {"halfStep", CellShape::HalfStep},
    };
    for (const auto& [n, s] : kNames) {
        if (n == name) return s;
    }
    return std::nullopt;
}

// Image pixel → world xy on the ground plane at height z, for a tile drawn on a cell.
glm::vec2 tilePixelToWorld(glm::vec2 px, glm::ivec2 cell, float z, const TileInfo& tile, int T) {
    const float left = float((cell.x - cell.y - 1) * T + tile.offset.x);
    const float top =
        float((cell.x + cell.y + 2) * T) / 2.0f - z - float(tile.size.y) + float(tile.offset.y);
    const float sx = left + px.x;
    const float sy = top + px.y;
    return {(sx + 2.0f * (sy + z)) / 2.0f, (2.0f * (sy + z) - sx) / 2.0f};
}

void tileColliders(const TiledMap& tiled, const TileMap& map, glm::ivec2 cell, int floor, TileId id,
                   float zOffset, std::vector<Collider>& out) {
    const TileInfo& tile = tiled.tiles[id];
    if (tile.collision.empty()) return;
    const std::uint8_t level = map.level(cell, floor);
    if (level == kHole) return;
    const float z = float(level) * float(map.levelHeight()) + zOffset;
    const float height = float(propertyNumber(tile.properties, "zTop", double(map.levelHeight())));
    const int T = map.tileSize();
    for (const TileShape& s : tile.collision) {
        Collider c;
        c.zBottom = z;
        c.zTop = z + height;
        std::vector<glm::vec2> px;
        switch (s.kind) {
        case ShapeKind::Rectangle:
            px = {s.pos, s.pos + glm::vec2(s.size.x, 0), s.pos + s.size,
                  s.pos + glm::vec2(0, s.size.y)};
            break;
        case ShapeKind::Ellipse:
            for (int i = 0; i < 16; ++i) {
                float sn = 0.0f, cs = 0.0f;
                det::sincos(float(i) * det::kTwoPi / 16.0f, sn, cs);
                px.push_back(s.pos + s.size * 0.5f + s.size * 0.5f * glm::vec2(cs, sn));
            }
            break;
        case ShapeKind::Polygon:
        case ShapeKind::Polyline:
            for (const glm::vec2 p : s.points) px.push_back(s.pos + p);
            c.closed = s.kind == ShapeKind::Polygon;
            break;
        default:
            break;
        }
        if (px.size() < 2) continue;
        for (const glm::vec2 p : px) c.points.push_back(tilePixelToWorld(p, cell, z, tile, T));
        out.push_back(std::move(c));
    }
}

// Interpolate four seeded density samples in map space. Integer interpolation
// keeps clusters identical across chunk boundaries and platforms.
float clusterFactor(glm::ivec2 cell, int floor, int span, std::uint32_t seed) {
    if (span == 0) return 1;
    const glm::ivec2 origin = cell / span;
    const auto sample = [&](int dx, int dy) {
        const auto h = cellHash(origin + glm::ivec2(dx, dy), floor);
        return int((splitMix64(std::uint64_t(h) << 32 | seed) >> 56));
    };
    const int x = cell.x % span, y = cell.y % span;
    const auto row = [&](int dy) { return (span - x) * sample(0, dy) + x * sample(1, dy); };
    const int value = ((span - y) * row(0) + y * row(1)) / (span * span);
    return float(std::clamp(value - 64, 0, 128)) / 64.0f;
}

} // namespace

BuiltMap buildTileMap(const TiledMap& tiled) {
    BuiltMap out{TileMap({.tileSize = tiled.tileSize,
                          .levelHeight = tiled.levelHeight,
                          .size = tiled.size,
                          .floors = tiled.floors}),
                 tiled.colliders};
    TileMap& map = out.map;
    const auto cellOf = [&](std::size_t i) {
        return glm::ivec2(int(i % std::size_t(tiled.size.x)), int(i / std::size_t(tiled.size.x)));
    };

    for (const TileLayer* l : tiled.layers("Height")) {
        for (std::size_t i = 0; i < l->cells.size(); ++i) {
            if (l->cells[i] == kNoTile) continue;
            const Properties& p = tiled.tiles[l->cells[i]].properties;
            const glm::ivec2 cell = cellOf(i);
            if (propertyFlag(p, "hole")) {
                map.setLevel(cell, kHole, l->floor);
                continue;
            }
            map.setLevel(
                cell,
                static_cast<std::uint8_t>(std::clamp(int(propertyNumber(p, "level", 0)), 0, 254)),
                l->floor);
            if (const auto shape = shapeFromName(propertyText(p, "shape", "full"))) {
                map.setShape(cell, *shape, l->floor);
            } else {
                log::warn("{}: unknown shape '{}'", tiled.path, propertyText(p, "shape"));
            }
            if (findProperty(p, "terrain")) {
                map.setTerrain(cell, static_cast<std::uint8_t>(propertyNumber(p, "terrain")),
                               l->floor);
            }
        }
    }

    const auto masks = tiled.layers("DetailExclude");
    const auto excluded = [&](int floor, std::size_t i) {
        return std::ranges::any_of(masks, [&](const TileLayer* mask) {
            return mask->floor == floor && mask->cells[i] != kNoTile;
        });
    };

    // The first Ground layer of a floor replaces the tops; later ones and Decor layers add decor.
    std::vector<bool> groundDone(std::size_t(tiled.floors), false);
    for (const TileLayer& l : tiled.tileLayers) {
        const bool ground = l.cls == "Ground";
        if (!ground && l.cls != "Decor") continue;
        const bool decal = !ground && propertyFlag(l.properties, "detailDecal");
        const bool tops = ground && !groundDone[std::size_t(l.floor)];
        if (ground) groundDone[std::size_t(l.floor)] = true;
        for (std::size_t i = 0; i < l.cells.size(); ++i) {
            const TileId t = l.cells[i];
            if (t == kNoTile) continue;
            const glm::ivec2 cell = cellOf(i);
            if (decal && (excluded(l.floor, i) || map.shape(cell, l.floor) != CellShape::Full ||
                          map.level(cell, l.floor) == kHole))
                continue;
            if (tops) {
                map.setTopTile(cell, t, l.floor);
            } else {
                map.addDecor({.cell = cell,
                              .floor = l.floor,
                              .tile = t,
                              .surface = l.surface,
                              .zOffset = l.zOffset,
                              .flipX = (l.flips[i] & 1) != 0});
            }
            if (!decal)
                tileColliders(tiled, map, cell, l.floor, t, tops ? 0.0f : l.zOffset, out.colliders);
        }
    }

    for (const TileLayer* l : tiled.layers("CliffFace")) {
        const bool south = propertyText(l->properties, "face", "south") != "east";
        for (std::size_t i = 0; i < l->cells.size(); ++i) {
            if (l->cells[i] != kNoTile) map.setFaceTile(cellOf(i), south, l->cells[i], l->floor);
        }
    }

    // Ground cover (M8.3): every painted cell scatters from the layer's set, `density` items
    // per cell times the painted tile's own `density` (1 by default).
    const auto seed = coverSeed(tiled);
    for (const TileLayer* l : tiled.layers("GroundCover")) {
        const auto brush = readBiome(l->properties);
        if (findProperty(l->properties, "biomeBrush") && !brush) {
            log::warn("{}: invalid biome brush on {}", tiled.path, l->name);
            continue;
        }
        const std::string set = coverSetPath(tiled, *l);
        std::size_t index = 0;
        while (index < tiled.coverSets.size() && tiled.coverSets[index].path != set) ++index;
        if (set.empty() || index == tiled.coverSets.size()) continue; // logged when parsed
        const auto density = static_cast<float>(propertyNumber(l->properties, "density", 3.0));
        for (std::size_t i = 0; i < l->cells.size(); ++i) {
            const TileId t = l->cells[i];
            if (t == kNoTile) continue;
            const float own =
                t < tiled.tiles.size()
                    ? static_cast<float>(propertyNumber(tiled.tiles[t].properties, "density", 1.0))
                    : 1.0f;
            float count = density * own;
            if (brush) {
                if (excluded(l->floor, i) || !(count > 0) || !std::isfinite(count)) continue;
                count = std::min(
                    64.f, count * clusterFactor(cellOf(i), l->floor, brush->clusterSize, seed));
                if (count == 0) continue;
            }
            map.addCover({.cell = cellOf(i),
                          .floor = l->floor,
                          .set = static_cast<std::uint16_t>(index),
                          .density = count});
        }
    }
    return out;
}

std::string coverSetPath(const TiledMap& tiled, const TileLayer& layer) {
    const std::string file = propertyText(layer.properties, "set");
    if (file.empty()) return file;
    return std::filesystem::path(joinFolder(folderOf(tiled.path), file))
        .lexically_normal()
        .generic_string();
}

} // namespace obskur::world

namespace obskur::assets {

std::optional<world::TiledMap> AssetTraits<world::TiledMap>::decode(LoadContext& ctx) {
    const std::string text(ctx.bytes.begin(), ctx.bytes.end());
    auto map = world::parseTiledMap(
        text, ctx.path, [&ctx](std::string_view relative) { return ctx.read(relative); });
    return map;
}

world::TiledMap AssetTraits<world::TiledMap>::placeholder() {
    world::TiledMap map;
    map.size = {1, 1};
    return map;
}

} // namespace obskur::assets
