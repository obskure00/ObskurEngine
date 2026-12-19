#include "editor/geometry.hpp"
#include "sim/scene/map_loader.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace obskur::editor {
namespace {
using Json = MapSession::Json;
std::optional<world::TiledMap> load(const MapDocument& doc, const assets::Vfs& files,
                                    const std::string& bytes) {
    return world::parseTiledMap(bytes, doc.path(), [&](std::string_view file) {
        auto path = doc.resolve(file);
        return path ? files.read(*path) : std::nullopt;
    });
}

void property(Json& node, const std::string& name, const std::string& type, const Json& value) {
    auto& props = node["properties"];
    for (auto& p : props)
        if (p.at("name") == name) {
            p["type"] = type;
            p["value"] = value;
            return;
        }
    props.push_back({{"name", name}, {"type", type}, {"value", value}});
}
std::string layerName(Brush brush) {
    switch (brush) {
    case Brush::Cutaway:
        return "Cutaways";
    case Brush::Structure:
        return "Entities";
    case Brush::Foliage:
        return "GroundCover";
    case Brush::Exclude:
        return "DetailExclude";
    case Brush::Decal:
        return "Decor";
    case Brush::Height:
        return "Height";
    case Brush::Ground:
        return "Ground";
    case Brush::SouthCliff:
    case Brush::EastCliff:
        return "CliffFace";
    case Brush::Collision:
    case Brush::BlockEast:
    case Brush::BlockSouth:
        return "Collision";
    case Brush::Light:
        return "Lights";
    case Brush::Zone:
        return "Zones";
    case Brush::Spawn:
    case Brush::Warp:
        return "Entities";
    }
    return {};
}
bool matches(const Json& layer, Brush brush, int floor, const world::Biome& biome) {
    if (WorldWorkspace::story(layer) != floor || WorldWorkspace::kind(layer) != layerName(brush))
        return false;
    if (brush == Brush::Foliage) {
        const auto* name = WorldWorkspace::property(layer, "biomeBrush");
        return name && *name == biome.name;
    }
    if (brush == Brush::Decal) {
        const auto* flag = WorldWorkspace::property(layer, "detailDecal");
        return flag && *flag == true;
    }
    if (brush != Brush::SouthCliff && brush != Brush::EastCliff) return true;
    const auto* face = WorldWorkspace::property(layer, "face");
    return (face && *face == "east") == (brush == Brush::EastCliff);
}
int allocate(Json& root, const char* key) {
    const auto id = root.at(key).get<int>();
    if (id == std::numeric_limits<int>::max()) return 0;
    root[key] = id + 1;
    return id;
}
bool destination(const MapDocument& doc, const assets::Vfs& files, const Geometry& g) {
    const auto path = doc.resolve(g.targetMap);
    if (!path || !path->ends_with(".tmj") || g.targetSpawn.empty()) return false;
    auto other =
        *path == doc.path() ? doc : MapDocument::open(*path, files.readText(*path).value_or(""));
    if (!other.editable()) return false;
    for (const auto& layer : other.root().at("layers"))
        if (layer.at("type") == "objectgroup" && WorldWorkspace::kind(layer) == "Entities")
            for (const auto& o : layer.at("objects"))
                if (WorldWorkspace::kind(o) == "Spawn" && o.contains("name") &&
                    o.at("name") == g.targetSpawn)
                    return true;
    return false;
}
} // namespace

bool Geometry::refresh(const MapDocument& doc, const assets::Vfs& files) {
    preview.reset();
    route.reset();
    grid = {};
    palette.clear();
    brushes.clear();
    source = doc.serialize().value_or("");
    if (source.empty()) return false;
    // The runtime indexes floors directly when building ground layers.
    for (const auto& layer : doc.root().at("layers")) {
        const int floor = WorldWorkspace::story(layer);
        if (floor < 0 || floor == std::numeric_limits<int>::max()) return false;
    }
    const auto tiled = load(doc, files, source);
    if (!tiled) return false;
    for (const auto* layer : tiled->layers("GroundCover")) {
        if (const auto preset = world::readBiome(layer->properties))
            brushes.emplace(std::make_pair(layer->floor, preset->name), *preset);
    }
    preview = world::buildTileMap(*tiled);
    previewWalls(*tiled, files);
    grid = rpg::NavGrid::build(preview->map, scene::colliderWalls(preview->colliders), {});
    palette.emplace(0, "Erase");
 // Global IDs may contain gaps. Collection tiles use their explicit local IDs.
    for (const auto& ts : doc.root().at("tilesets")) {
        const auto path = doc.resolve(ts.at("source").get<std::string>());
        if (!path) continue;
        const auto data = Json::parse(files.readText(*path).value_or(""), nullptr, false);
        if (!data.is_object()) continue;
        const int base = ts.at("firstgid").get<int>();
        auto add = [&](int i, std::string label) {
            if (i >= 0 && i <= 0x0fffffff - base)
                palette[base + i] = std::format("{}  {} {}", base + i, *path, label);
        };
        if (data.contains("image") && data.contains("tilecount") &&
            data.at("tilecount").is_number_integer())
            for (int i = 0;
                 i < data.at("tilecount").get<int>() && i < static_cast<int>(tiled->tiles.size());
                 ++i)
                add(i, "");
        if (data.contains("tiles") && data.at("tiles").is_array())
            for (const auto& tile : data.at("tiles")) {
                if (!tile.contains("id") || !tile.at("id").is_number_integer()) continue;
                std::string label;
                if (tile.contains("properties"))
                    for (const auto& prop : tile.at("properties")) {
                        if (!prop.contains("name") || !prop.at("name").is_string() ||
                            !prop.contains("value"))
                            continue;
                        const auto key = prop.at("name").get<std::string>();
                        if (key == "level" || key == "shape" || key == "style" ||
                            key == "density" || key == "terrain" || key == "hole")
                            label += key + "=" + prop.at("value").dump() + " ";
                    }
                add(tile.at("id").get<int>(), label);
            }
    }
    return true;
}
void Geometry::path(int floor) {
    route.reset();
    if (preview && grid.walkable({from, floor}) && grid.walkable({to, floor}))
        route = rpg::findPath(grid, {from, floor}, {to, floor});
}

bool Geometry::apply(MapSession& session, const assets::Vfs& files, int floor, glm::ivec2 cell,
                     int replace) {
    const auto& doc = session.document();
    if (!doc.editable() || floor < 0 || size.x <= 0 || size.y <= 0 || cell.x < 0 || cell.y < 0)
        return false;
    if (brush == Brush::Structure) return !replace && stamp(session, files, floor, cell);
    auto tree = doc.root();
    const int width = tree.at("width").get<int>(), height = tree.at("height").get<int>();
    if (width > std::numeric_limits<int>::max() / 16 ||
        height > std::numeric_limits<int>::max() / 16 || cell.x > width - size.x ||
        cell.y > height - size.y)
        return false;
    const bool paint = brush <= Brush::EastCliff || brush >= Brush::Foliage;
    if (brush == Brush::Foliage && (!biome.valid() || !doc.resolve(biome.set))) return false;
    const auto kind = layerName(brush);
    if (kind.empty() || !preview || floor >= preview->map.floorCount() ||
        (paint && (!palette.contains(gid) || replace)))
        return false;
    auto& layers = tree.at("layers");
    auto it = std::find_if(layers.begin(), layers.end(), [&](const Json& l) {
        if (!matches(l, brush, floor, biome)) return false;
        if (!replace) return true;
        if (l.at("type") != "objectgroup") return false;
        return std::ranges::any_of(l.at("objects"),
                                   [&](const Json& o) { return o.at("id") == replace; });
    });
    if (brush == Brush::Foliage && it != layers.end() &&
        std::any_of(it + 1, layers.end(),
                    [&](const Json& l) { return matches(l, brush, floor, biome); }))
        return false;
    if (it == layers.end()) {
        if (replace || (paint && !gid)) return false;
        int id = allocate(tree, "nextlayerid");
        if (!id) return false;
        Json l = {{"id", id},      {"name", kind},
                  {"class", kind}, {"type", paint ? "tilelayer" : "objectgroup"},
                  {"x", 0},        {"y", 0}};
        if (floor) property(l, "floor", "int", floor);
        if (brush == Brush::Decal) {
            property(l, "detailDecal", "bool", true);
            property(l, "surface", "string", "flat");
            property(l, "zOffset", "float", 1.0);
        }
        if (kind == "CliffFace")
            property(l, "face", "string", brush == Brush::EastCliff ? "east" : "south");
        if (paint) {
            l["width"] = width;
            l["height"] = height;
            l["data"] = std::vector<int>(std::size_t(width) * std::size_t(height));
        } else
            l["objects"] = Json::array();
        layers.push_back(std::move(l));
        it = layers.end() - 1;
    }
    auto& layer = *it;
    if (brush == Brush::Foliage && gid) {
        layer["name"] = biome.name;
        property(layer, "biomeBrush", "string", biome.name);
        property(layer, "set", "file", biome.set);
        property(layer, "density", "float", biome.density);
        property(layer, "clusterSize", "int", biome.clusterSize);
    }
    MapSession::Selection selection;
    if (paint) {
        if (layer.at("type") != "tilelayer" || layer.at("width") != width ||
            layer.at("height") != height)
            return false;
        for (int y = cell.y; y < cell.y + size.y; ++y)
            for (int x = cell.x; x < cell.x + size.x; ++x)
                layer.at("data").at(std::size_t(y) * std::size_t(width) + std::size_t(x)) = gid;
    } else {
        if (layer.at("type") != "objectgroup") return false;
        auto& objects = layer.at("objects");
        const auto cls = brush == Brush::Cutaway ? "Cutaway"
                         : brush == Brush::Spawn ? "Spawn"
                         : brush == Brush::Warp  ? "Warp"
                         : kind == "Collision"   ? "Wall"
                         : brush == Brush::Light ? "Light"
                                                 : "Zone";
        Json obj;
        if (replace) {
            auto old = std::find_if(objects.begin(), objects.end(),
                                    [&](const Json& o) { return o.at("id") == replace; });
            if (old == objects.end() || WorldWorkspace::kind(*old) != cls ||
                old->contains("polygon") || old->contains("ellipse"))
                return false;
            obj = *old;
            obj.erase("polyline");
            obj.erase("point");
        } else {
            const int id = allocate(tree, "nextobjectid");
            if (!id) return false;
            obj = {{"id", id}, {"type", cls}};
        }
        const bool point = brush == Brush::Spawn || brush == Brush::Light;
        const int dx = size.x * 16, dy = size.y * 16;
        obj["name"] = name;
        obj["x"] = cell.x * 16 + (point ? 8 : 0);
        obj["y"] = cell.y * 16 + (point ? 8 : 0);
        if (point)
            obj["point"] = true;
        else {
            obj["width"] = dx;
            obj["height"] = dy;
        }
        if (kind == "Collision") {
            if (bottom >= top) return false;
            property(obj, "zBottom", "int", bottom);
            property(obj, "zTop", "int", top);
            if (brush != Brush::Collision) {
                const bool east = brush == Brush::BlockEast;
                obj["width"] = 0;
                obj["height"] = 0;
                obj["polyline"] = Json::array(
                    {{{"x", east ? dx : 0}, {"y", east ? 0 : dy}}, {{"x", dx}, {"y", dy}}});
            }
        } else if (brush == Brush::Cutaway) {
            if (!hideRoof && !hideWalls) return false;
            const auto* anchor = doc.object(structureRoot);
            if (!anchor) return false;
            const auto* group = WorldWorkspace::property(*anchor, "structureRoot");
            if (!group || *group != structureRoot) return false;
            property(obj, "structureRoot", "object", structureRoot);
            property(obj, "hideRoof", "bool", hideRoof);
            property(obj, "hideWalls", "bool", hideWalls);
        } else if (brush == Brush::Light) {
            if (!std::isfinite(radius) || radius <= 0 || !std::isfinite(intensity) || intensity < 0)
                return false;
            property(obj, "radius", "float", radius);
            property(obj, "intensity", "float", intensity);
        } else if (brush == Brush::Zone) {
            if (!std::isfinite(exposure)) return false;
            property(obj, "exposure", "float", exposure);
        } else if (brush == Brush::Spawn) {
            if (name.empty()) return false;
            for (const auto& l : layers)
                if (l.at("type") == "objectgroup" && WorldWorkspace::kind(l) == "Entities")
                    for (const auto& o : l.at("objects"))
                        if (o.at("id") != replace && WorldWorkspace::kind(o) == "Spawn" &&
                            o.contains("name") && o.at("name") == name)
                            return false;
        } else {
            if (!destination(doc, files, *this)) return false;
            property(obj, "targetMap", "file", targetMap);
            property(obj, "targetSpawn", "string", targetSpawn);
        }
        selection.push_back(obj.at("id").get<int>());
        if (replace) {
            for (auto& old : objects)
                if (old.at("id") == replace) old = obj;
        } else
            objects.push_back(std::move(obj));
    }
    // Validate external references and tile IDs with the same parser as the game.
    const auto bytes = tree.dump(-1, ' ', false, Json::error_handler_t::replace);
    const auto parsed = load(doc, files, bytes);
    if (!parsed) return false;
    if (brush == Brush::Foliage) {
        const auto path = doc.resolve(biome.set);
        if (!std::ranges::any_of(parsed->coverSets, [&](const auto& set) {
                return set.path == *path && set.first < set.end;
            }))
            return false;
    }
    return session.commit(std::move(tree), std::move(selection));
}
} // namespace obskur::editor
