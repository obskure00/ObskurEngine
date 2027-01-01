#include "sim/scene/map_loader.hpp"

#include "core/log.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/cutaway.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/detail.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

namespace obskur::scene {

using world::kNoTile;
using world::TileId;

namespace {

using world::CliffRule;

// How many conditions a rule sets: more specific rules are tried first.
int specificity(const CliffRule& r) {
    return (r.edge >= 0 ? 1 : 0) + (r.row != world::CliffRow::Any ? 1 : 0) +
           (r.terrain >= 0 ? 1 : 0);
}

std::vector<std::string_view> splitStyle(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == ',')) ++i;
        std::size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != ',') ++j;
        if (j > i) out.push_back(text.substr(i, j - i));
        i = j;
    }
    return out;
}

int indexOf(std::string_view value, std::initializer_list<std::string_view> names) {
    int i = 0;
    for (const std::string_view n : names) {
        if (n == value) return i;
        ++i;
    }
    return -1;
}

void addStyleEntry(world::TerrainStyle& style, std::string_view entry, TileId id,
                   std::string_view path) {
    const std::size_t colon = entry.find(':');
    const std::string_view key = entry.substr(0, colon);
    const std::string_view value = colon == std::string_view::npos ? "" : entry.substr(colon + 1);
    const auto bad = [&] { log::warn("{}: tile {}: bad style '{}'", path, id, entry); };
    const auto byte = [](std::string_view part, int& number) {
        if (part.empty() || part.front() == '-') return false;
        const auto* end = part.data() + part.size();
        const auto parsed = std::from_chars(part.data(), end, number);
        return parsed.ec == std::errc{} && parsed.ptr == end && number <= 255;
    };
    if (key == "blend") {
        // from/to/edges/corners. Only isolated diagonals get a corner.
        auto rest = value;
        int parts[4]{};
        for (int i = 0; i < 4; ++i) {
            const auto slash = rest.find('/');
            if ((slash == std::string_view::npos) != (i == 3) ||
                !byte(rest.substr(0, slash), parts[i]))
                return bad();
            if (i < 3) rest.remove_prefix(slash + 1);
        }
        const auto edges = static_cast<unsigned>(parts[2]);
        const auto corners = static_cast<unsigned>(parts[3]);
        if (parts[0] == parts[1] || edges > 15 || corners > 15 || !(edges | corners) ||
            (corners & (edges | (edges >> 1) | (edges << 3))))
            return bad();
        for (auto& rule : style.transitions) {
            if (rule.from == parts[0] && rule.to == parts[1] && rule.edges == edges &&
                rule.corners == corners) {
                rule.tiles.push_back(id);
                return;
            }
        }
        style.transitions.push_back({parts[0], parts[1], edges, corners, {id}});
        return;
    }
    if (key == "top") {
        int terrain = 0;
        if (!byte(value, terrain)) return bad();
        if (style.tops.size() <= std::size_t(terrain)) style.tops.resize(std::size_t(terrain) + 1);
        style.tops[std::size_t(terrain)].push_back(id);
        return;
    }
    if (key == "southCliff" || key == "eastCliff") {
        // <edge>[/<row>[/<terrain>]]: a plain edge tile, or a rule (roadmap M4.5).
        std::string_view parts[3];
        int n = 0;
        std::string_view rest = value;
        while (n < 3) {
            const std::size_t slash = rest.find('/');
            parts[n++] = rest.substr(0, slash);
            if (slash == std::string_view::npos) break;
            rest = rest.substr(slash + 1);
        }
        const bool south = key == "southCliff";
        const int edge =
            parts[0] == "any" ? -1 : indexOf(parts[0], {"left", "middle", "right", "single"});
        if (edge < 0 && parts[0] != "any") return bad();
        if (n == 1 && edge >= 0) {
            (south ? style.southCliff : style.eastCliff)[edge] = id;
            return;
        }
        CliffRule rule;
        rule.south = south;
        rule.edge = edge;
        if (n >= 2) {
            const int row = indexOf(parts[1], {"any", "top", "middle", "bottom", "single"});
            if (row < 0) return bad();
            rule.row = static_cast<world::CliffRow>(row);
        }
        if (n >= 3 && parts[2] != "any") {
            int terrain = 0;
            for (const char c : parts[2]) {
                if (c < '0' || c > '9' || terrain > 255) return bad();
                terrain = terrain * 10 + (c - '0');
            }
            if (parts[2].empty() || terrain > 255) return bad();
            rule.terrain = terrain;
        }
        for (world::CliffRule& r : style.cliffRules) {
            if (r.south == rule.south && r.edge == rule.edge && r.row == rule.row &&
                r.terrain == rule.terrain) {
                r.tiles.push_back(id);
                return;
            }
        }
        rule.tiles.push_back(id);
        style.cliffRules.push_back(std::move(rule));
        return;
    }
    if (key == "ramp") {
        const int dir = indexOf(value, {"N", "E", "S", "W"});
        if (dir < 0) return bad();
        style.ramp[dir] = id;
        return;
    }
    if (key == "stairs") {
        const int dir = indexOf(value, {"N", "S"});
        if (dir < 0) return bad();
        style.stairs[dir] = id;
        return;
    }
    if (key == "rampSouthSide") {
        const int dir = indexOf(value, {"E", "W"});
        if (dir < 0) return bad();
        style.rampSouthSide[dir] = id;
        return;
    }
    if (key == "rampEastSide") {
        const int dir = indexOf(value, {"N", "S"});
        if (dir < 0) return bad();
        style.rampEastSide[dir] = id;
        return;
    }
    bad();
}

const assets::Image* imageOf(const world::TiledMap& tiled, const std::string& path) {
    for (const auto& [name, image] : tiled.images) {
        if (name == path) return &image;
    }
    return nullptr;
}

// The tile's animation, if every frame has the tile's size.
bool usableAnimation(const world::TiledMap& tiled, TileId id) {
    const world::TileInfo& tile = tiled.tiles[id];
    if (tile.animation.size() < 2) return false;
    for (const world::TileFrame& f : tile.animation) {
        if (f.tile == kNoTile || f.tile >= tiled.tiles.size() ||
            tiled.tiles[f.tile].size != tile.size) {
            log::warn("{}: tile {}: animation frames differ in size; not animated", tiled.path, id);
            return false;
        }
    }
    return true;
}

void copyTile(const world::TiledMap& tiled, TileId id, assets::Image& out, int dx) {
    const world::TileInfo& tile = tiled.tiles[id];
    const assets::Image* src = imageOf(tiled, tile.image);
    if (src == nullptr) return;
    // Clip once per frame. The transparent margins belong to this frame, including
    // when it is embedded partway along an animation strip.
    const int left = std::max(tile.pos.x, 0);
    const int top = std::max(tile.pos.y, 0);
    if (left >= src->width || top >= src->height || tile.pos.x <= -tile.size.x ||
        tile.pos.y <= -tile.size.y)
        return;
    const int x0 = left - tile.pos.x;
    const int y0 = top - tile.pos.y;
    const int width = std::min(tile.size.x - x0, src->width - left);
    const int height = std::min(tile.size.y - y0, src->height - top);
    for (int y = 0; y < height; ++y) {
        const auto from = std::size_t(top + y) * std::size_t(src->width) + std::size_t(left);
        const auto to = std::size_t(y0 + y) * std::size_t(out.width) + std::size_t(dx + x0);
        std::memcpy(out.pixels.data() + 4 * to, src->pixels.data() + 4 * from,
                    4 * std::size_t(width));
    }
}

// FNV-1a, 32-bit.
std::uint32_t fnv32(std::string_view s) {
    std::uint32_t h = 2166136261u;
    for (const char c : s) {
        h ^= static_cast<std::uint8_t>(c);
        h *= 16777619u;
    }
    return h;
}

std::optional<FieldValue> fieldOf(const world::Property& p) {
    if (p.type == "bool") return FieldValue::ofBool(p.flag);
    if (p.type == "int" || p.type == "float" || p.type == "object") {
        return FieldValue::ofNumber(p.number);
    }
    if (p.type == "class") {
        // A vector written as a class with members x, y, z, w.
        static const char* kAxes[] = {"x", "y", "z", "w"};
        std::vector<double> list;
        for (const char* axis : kAxes) {
            const world::Property* m = world::findProperty(p.members, axis);
            if (m == nullptr) break;
            list.push_back(m->number);
        }
        if (list.empty() || list.size() != p.members.size()) return std::nullopt;
        return FieldValue::ofList(std::move(list));
    }
    // string, file, color, and enums (Tiled writes them as their text by default).
    if (!p.propertyType.empty() && p.text.empty()) return FieldValue::ofNumber(p.number);
    return FieldValue::ofText(p.text);
}

// Bind typed Tiled references once. A missing root or malformed rectangle
// must never hide unrelated buildings (including ungrouped objects).
std::uint32_t reference(const world::MapObject& obj, std::string_view key) {
    const auto* p = world::findProperty(obj.properties, key);
    if (!p || p->type != "object" || !(p->number >= 1 && p->number <= 4294967295.0) ||
        p->number != std::floor(p->number))
        return 0;
    return static_cast<std::uint32_t>(p->number);
}

void bindCutaway(entt::registry& reg, entt::entity entity, const world::MapObject& part,
                 const std::vector<const world::MapObject*>& rooms) {
    if (rooms.empty()) return;
    const auto role = world::propertyText(part.properties, "moduleRole");
    const bool roof = role == "roof";
    if (!roof && role != "wall" && role != "corner" && role != "arch" && role != "window" &&
        role != "ivy")
        return;
    const auto id = reference(part, roof ? "roofGroup" : "structureRoot");
    if (!id) return;
    for (const auto* room : rooms) {
        if (reference(*room, "structureRoot") != id ||
            !world::propertyFlag(room->properties, roof ? "hideRoof" : "hideWalls", roof))
            continue;
        const glm::vec2 lo(room->pos);
        reg.get_or_emplace<Cutaway>(entity).rooms.push_back({lo, lo + room->size, room->floor});
    }
}

} // namespace

world::TerrainStyle terrainStyleOf(const world::TiledMap& tiled) {
    world::TerrainStyle style;
    style.tiles.resize(tiled.tiles.size());
    for (std::size_t i = 0; i < tiled.tiles.size(); ++i) {
        const TileId id = static_cast<TileId>(i);
        const world::TileInfo& tile = tiled.tiles[i];
        world::TerrainStyle::TileDraw& draw = style.tiles[i];
        draw.size = tile.size;
        draw.offset = tile.offset;
        if (const auto* w = world::findProperty(tile.properties, "topWeight")) {
            if (w->type == "int" && w->number >= 1 && w->number <= 65535 &&
                w->number == std::floor(w->number)) {
                draw.topWeight = static_cast<std::uint16_t>(w->number);
            } else {
                log::warn("{}: tile {}: expected topWeight integer 1..65535, using 1", tiled.path,
                          id);
            }
        }
        draw.water = world::propertyFlag(tile.properties, "water");
        draw.reveal = world::propertyFlag(tile.properties, "reveal");
        draw.cycle = static_cast<std::uint8_t>(
            std::clamp(static_cast<int>(world::propertyNumber(tile.properties, "cycle")), 0,
                       static_cast<int>(fx::kMaxCycleTables)));
        if (usableAnimation(tiled, id)) {
            draw.frames =
                static_cast<std::uint16_t>(std::min<std::size_t>(tile.animation.size(), 0xffff));
            draw.frameMs = static_cast<std::uint16_t>(
                std::clamp(tile.animation.front().durationMs, 1, 0xffff));
        }
        const std::string text = world::propertyText(tile.properties, "style");
        for (const std::string_view entry : splitStyle(text)) {
            addStyleEntry(style, entry, id, tiled.path);
        }
    }
    std::stable_sort(
        style.cliffRules.begin(), style.cliffRules.end(),
        [](const CliffRule& a, const CliffRule& b) { return specificity(a) > specificity(b); });
    // Ground-cover sets (M8.3): every tile of a set is an item.
    for (const world::CoverSetRef& ref : tiled.coverSets) {
        world::TerrainStyle::CoverSet set;
        for (TileId id = ref.first; id < ref.end && id < tiled.tiles.size(); ++id) {
            const world::Properties& p = tiled.tiles[id].properties;
            set.items.push_back(
                {.tile = id,
                 .weight = static_cast<float>(world::propertyNumber(p, "weight", 1)),
                 .sway = static_cast<float>(world::propertyNumber(p, "sway", 0.5)),
                 .bend = static_cast<float>(world::propertyNumber(p, "bend", 3))});
        }
        style.coverSets.push_back(std::move(set));
    }
    style.coverSeed = world::coverSeed(tiled);
    return style;
}

std::vector<TileId> drawnTiles(const world::TiledMap& tiled, const world::TerrainStyle& style) {
    std::vector<TileId> out;
    const auto add = [&](TileId id) {
        if (id != kNoTile && id < tiled.tiles.size()) out.push_back(id);
    };
    for (const auto& variants : style.tops) {
        for (const TileId id : variants) add(id);
    }
    for (const auto& rule : style.transitions) {
        for (const TileId id : rule.tiles) add(id);
    }
    for (const TileId id : style.southCliff) add(id);
    for (const TileId id : style.eastCliff) add(id);
    for (const TileId id : style.ramp) add(id);
    for (const TileId id : style.stairs) add(id);
    for (const TileId id : style.rampSouthSide) add(id);
    for (const TileId id : style.rampEastSide) add(id);
    for (const world::CliffRule& r : style.cliffRules) {
        for (const TileId id : r.tiles) add(id);
    }
    for (const world::TileLayer& l : tiled.tileLayers) {
        if (l.cls != "Ground" && l.cls != "Decor" && l.cls != "CliffFace") continue;
        for (const TileId id : l.cells) add(id);
    }
    for (const world::TerrainStyle::CoverSet& set : style.coverSets) {
        for (const auto& item : set.items) add(item.tile);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

assets::Image tileImage(const world::TiledMap& tiled, TileId id) {
    if (id >= tiled.tiles.size()) return {};
    const world::TileInfo& tile = tiled.tiles[id];
    if (tile.size.x <= 0 || tile.size.y <= 0) return {};
    if (!usableAnimation(tiled, id)) {
        assets::Image out(tile.size.x, tile.size.y);
        copyTile(tiled, id, out, 0);
        return out;
    }
    if (tile.animation.size() > std::size_t(std::numeric_limits<int>::max() / tile.size.x)) {
        log::warn("{}: tile {}: animation strip too wide", tiled.path, id);
        return {};
    }
    const int frames = static_cast<int>(tile.animation.size());
    assets::Image out(tile.size.x * frames, tile.size.y);
    for (int f = 0; f < frames; ++f) {
        copyTile(tiled, tile.animation[std::size_t(f)].tile, out, f * tile.size.x);
    }
    return out;
}

std::vector<world::WallSegment> colliderWalls(std::span<const world::Collider> colliders) {
    std::vector<world::WallSegment> out;
    for (const world::Collider& c : colliders) {
        const std::size_t n = c.points.size();
        if (n < 2) continue;
        const std::size_t edges = c.closed && n > 2 ? n : n - 1;
        for (std::size_t i = 0; i < edges; ++i) {
            const glm::vec2 a = c.points[i];
            const glm::vec2 b = c.points[(i + 1) % n];
            if (a == b) continue;
            out.push_back({.a = a, .b = b, .zBottom = c.zBottom, .zTop = c.zTop, .ledge = false});
        }
    }
    return out;
}

std::vector<Zone> mapZones(const world::TiledMap& tiled, const assets::Vfs* vfs) {
    using json = nlohmann::json;
    std::vector<Zone> out;
    for (const world::MapObject* o : tiled.objectsIn("Zones")) {
        Zone zone;
        zone.name = o->name.empty() ? std::format("zone {}", o->id) : o->name;
        const glm::vec2 p{o->pos.x, o->pos.y};
        switch (o->shape) {
        case world::ShapeKind::Rectangle:
            zone.polygon = {p, p + glm::vec2(o->size.x, 0.0f), p + o->size,
                            p + glm::vec2(0.0f, o->size.y)};
            break;
        case world::ShapeKind::Ellipse:
            for (int i = 0; i < 24; ++i) {
                const double a = double(i) * 2.0 * 3.14159265358979323846 / 24.0;
                zone.polygon.push_back(p + o->size * glm::vec2(0.5f + 0.5f * float(std::cos(a)),
                                                               0.5f + 0.5f * float(std::sin(a))));
            }
            break;
        case world::ShapeKind::Polygon:
            zone.polygon = o->points;
            break;
        default:
            break;
        }
        if (zone.polygon.size() < 3) {
            log::warn("{}: zone {} is not a rectangle, ellipse or polygon", tiled.path, zone.name);
            continue;
        }
        zone.priority = static_cast<int>(world::propertyNumber(o->properties, "priority", 0.0));
        zone.fade = static_cast<float>(world::propertyNumber(o->properties, "fade", 0.0));
        json overrides = json::object();
        if (const std::string preset = world::propertyText(o->properties, "environment");
            !preset.empty()) {
            const auto path = assets::resolveRelative(tiled.path, preset);
            const auto text = vfs != nullptr && path ? vfs->readText(*path) : std::nullopt;
            json j = text ? json::parse(*text, nullptr, false) : json();
            if (!j.is_object()) {
                log::warn("{}: zone {}: cannot read the preset {}", tiled.path, zone.name, preset);
            } else {
                j.erase("cycle"); // zones blend values; the base keeps its clock
                overrides = std::move(j);
            }
        }
        for (const world::Property& prop : o->properties) {
            if (prop.name == "priority" || prop.name == "fade" || prop.name == "environment") {
                continue;
            }
            if (prop.type == "bool") {
                overrides[prop.name] = prop.flag;
            } else if (prop.type == "int") {
                overrides[prop.name] = static_cast<long long>(std::llround(prop.number));
            } else if (prop.type == "float") {
                overrides[prop.name] = prop.number;
            } else if (prop.type == "color") {
                // Tiled writes #aarrggbb; presets take #rrggbb.
                std::string c = prop.text;
                if (c.size() == 9 && c[0] == '#') c = "#" + c.substr(3);
                overrides[prop.name] = c;
            } else {
                overrides[prop.name] = prop.text;
            }
        }
        zone.environment = overrides.dump();
        std::string error;
        if (!environmentFromJson(zone.environment, &error)) {
            log::warn("{}: zone {}: {}", tiled.path, zone.name, error);
            continue;
        }
        out.push_back(std::move(zone));
    }
    return out;
}

std::uint32_t mapIdOf(std::string_view path) {
    return fnv32(path);
}

std::vector<PrefabComponent> propertyOverrides(const world::Properties& props,
                                               std::string_view base) {
    std::vector<PrefabComponent> out;
    const auto component = [&](const std::string& type) -> PrefabComponent& {
        for (PrefabComponent& c : out) {
            if (c.type == type) return c;
        }
        out.push_back({type, {}, std::string(base)});
        return out.back();
    };
    for (const world::Property& p : props) {
        const std::size_t dot = p.name.find('.');
        if (dot != std::string::npos) {
            const std::string type = p.name.substr(0, dot);
            if (!findComponent(type)) continue;
            if (auto v = fieldOf(p)) component(type).fields.push_back({p.name.substr(dot + 1), *v});
            continue;
        }
        if (p.type != "class") continue;
        const std::string& type = p.propertyType.empty() ? p.name : p.propertyType;
        if (!findComponent(type)) continue;
        PrefabComponent& c = component(type);
        for (const world::Property& m : p.members) {
            if (auto v = fieldOf(m)) c.fields.push_back({m.name, *v});
        }
    }
    return out;
}

bool isStoredOnlyClass(std::string_view cls) {
    return cls == "Warp" || cls == "Spawn";
}

bool insideWarp(const Warp& warp, glm::vec3 p) {
    constexpr float kReach = 12.0f; // above or below the warp's ground
    if (std::abs(p.z - warp.z) > kReach || warp.polygon.size() < 3) return false;
    bool in = false;
    for (std::size_t i = 0, j = warp.polygon.size() - 1; i < warp.polygon.size(); j = i++) {
        const glm::vec2 a = warp.polygon[i];
        const glm::vec2 b = warp.polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            in = !in;
        }
    }
    return in;
}

MapInfo mapInfoOf(const world::TiledMap& tiled) {
    MapInfo info;
    info.displayName = world::propertyText(tiled.properties, "displayName");
    info.music = world::propertyText(tiled.properties, "music");
    info.ambience = world::propertyText(tiled.properties, "ambience");
    info.indoor = world::propertyFlag(tiled.properties, "indoor");
    info.encounters = world::propertyText(tiled.properties, "encounters");
    return info;
}

MapInstance instantiateMap(Scene& scene, const world::TiledMap& tiled,
                           std::span<const world::Collider> colliders, const MapSpawnDesc& desc) {
    MapInstance out;
    out.info = mapInfoOf(tiled);
    const std::vector<world::WallSegment> walls = colliderWalls(colliders);
    scene.physics().setStaticSegments(kMapColliderGroup, walls);
    out.walls = walls.size();

    scene.setZones(mapZones(tiled, desc.assets != nullptr ? &desc.assets->vfs() : nullptr));

    const std::uint32_t mapId = mapIdOf(tiled.path);
    std::vector<std::pair<std::string, assets::Handle<Prefab>>> prefabs;
    const auto prefabFor = [&](const std::string& cls) -> const Prefab* {
        for (const auto& [name, handle] : prefabs) {
            if (name == cls) return handle.valid() ? &*handle : nullptr;
        }
        assets::Handle<Prefab> handle;
        const std::string path =
            desc.prefabFolder.empty() ? cls + ".json" : desc.prefabFolder + "/" + cls + ".json";
        if (desc.assets == nullptr) {
            log::warn("{}: no asset manager to load prefab {}", tiled.path, path);
        } else if (!desc.assets->vfs().exists(path)) {
            log::warn("{}: no prefab {} for class {}", tiled.path, path, cls);
        } else {
            handle = desc.assets->loadNow<Prefab>(path);
            if (handle.state() != assets::AssetState::Ready) handle = {};
        }
        if (handle.valid()) out.handles.push_back(handle);
        prefabs.emplace_back(cls, handle);
        return handle.valid() ? &*handle : nullptr;
    };

    const PrefabContext ctx{desc.assets, &out.handles};
    auto rooms = tiled.objectsIn("Cutaways");
    std::erase_if(rooms, [&](const world::MapObject* room) {
        const auto id = reference(*room, "structureRoot");
        const auto* root = id ? tiled.object(id) : nullptr;
        if (root && root->layerClass == "Entities" && reference(*root, "structureRoot") == id &&
            room->cls == "Cutaway" && room->shape == world::ShapeKind::Rectangle &&
            room->rotation == 0 && room->size.x > 0 && room->size.y > 0 && room->floor >= 0 &&
            room->floor < tiled.floors)
            return false;
        log::warn("{}: invalid cutaway {}", tiled.path, room->id);
        return true;
    });
    for (const world::MapObject* o : tiled.objectsIn("Entities")) {
        if (o->cls == "Spawn") {
            glm::vec3 pos = o->pos;
            if (!o->hasZ) {
                const glm::ivec2 cell{static_cast<int>(std::floor(pos.x / float(tiled.tileSize))),
                                      static_cast<int>(std::floor(pos.y / float(tiled.tileSize)))};
                const auto z = scene.map().contains(cell)
                                   ? world::surfaceZ(scene.map(), cell, {pos.x, pos.y}, o->floor)
                                   : std::nullopt;
                pos.z = z.value_or(0.0f);
            }
            out.spawns.push_back({o->name, pos, world::propertyText(o->properties, "location")});
            continue;
        }
        if (o->cls == "Warp") {
            Warp w;
            w.object = o->id;
            w.name = o->name;
            w.floor = o->floor;
            const glm::vec2 at{o->pos.x, o->pos.y};
            if (o->points.size() >= 3) {
                w.polygon = o->points;
            } else {
                const glm::vec2 size = o->size.x > 0.0f && o->size.y > 0.0f
                                           ? o->size
                                           : glm::vec2(float(tiled.tileSize));
                w.polygon = {at, at + glm::vec2(size.x, 0.0f), at + size,
                             at + glm::vec2(0.0f, size.y)};
            }
            glm::vec2 centre{0.0f};
            for (const glm::vec2 q : w.polygon) centre += q;
            centre /= float(w.polygon.size());
            if (o->hasZ) {
                w.z = o->pos.z;
            } else {
                const glm::ivec2 cell{
                    static_cast<int>(std::floor(centre.x / float(tiled.tileSize))),
                    static_cast<int>(std::floor(centre.y / float(tiled.tileSize)))};
                const auto z = scene.map().contains(cell)
                                   ? world::surfaceZ(scene.map(), cell, centre, o->floor)
                                   : std::nullopt;
                w.z = z.value_or(0.0f);
            }
            const std::string target = world::propertyText(o->properties, "targetMap");
            if (!target.empty()) {
                w.targetMap = assets::resolveRelative(tiled.path, target).value_or(target);
            }
            w.targetSpawn = world::propertyText(o->properties, "targetSpawn");
            w.transition = world::propertyText(o->properties, "transition");
            if (w.targetMap.empty()) log::warn("{}: warp {} has no targetMap", tiled.path, o->id);
            out.warps.push_back(std::move(w));
            continue;
        }
        if (o->cls.empty() || isStoredOnlyClass(o->cls)) continue;
        const Prefab* prefab = prefabFor(o->cls);
        if (prefab == nullptr) continue;
        glm::vec3 pos = o->pos;
        if (!o->hasZ) {
            const glm::ivec2 cell{static_cast<int>(std::floor(pos.x / float(tiled.tileSize))),
                                  static_cast<int>(std::floor(pos.y / float(tiled.tileSize)))};
            const auto z = scene.map().contains(cell)
                               ? world::surfaceZ(scene.map(), cell, {pos.x, pos.y}, o->floor)
                               : std::nullopt;
            pos.z = z.value_or(0.0f);
        }
        const std::vector<PrefabComponent> overrides = propertyOverrides(o->properties, tiled.path);
        const entt::entity e = instantiate(scene, *prefab, pos, ctx, overrides);
        scene.registry().emplace_or_replace<PersistentId>(e, PersistentId{mapId, o->id});
        bindCutaway(scene.registry(), e, *o, rooms);
        if (world::propertyFlag(o->properties, "revealCorner"))
            scene.registry().emplace<RevealCorner>(e);
        if (!o->name.empty() && !scene.registry().all_of<Name>(e)) {
            scene.registry().emplace<Name>(e, Name{o->name});
        }
        if (o->flipX) {
            if (auto* sprite = scene.registry().try_get<Sprite>(e)) sprite->flip ^= 1u;
        }
        out.entities.push_back(e);
    }

    // Lights layers (§9.7, roadmap M5.4): each object is a light at its position, `height`
    // above the ground (16 by default) unless it has a `z`. Its properties are Light fields
    // ("radius", "color", "kind", ...); "Light.radius" style names work too.
    for (const world::MapObject* o : tiled.objectsIn("Lights")) {
        glm::vec3 pos = o->pos;
        if (!o->hasZ) {
            const glm::ivec2 cell{static_cast<int>(std::floor(pos.x / float(tiled.tileSize))),
                                  static_cast<int>(std::floor(pos.y / float(tiled.tileSize)))};
            const auto ground = scene.map().contains(cell)
                                    ? world::surfaceZ(scene.map(), cell, {pos.x, pos.y}, o->floor)
                                    : std::nullopt;
            pos.z = ground.value_or(0.0f) +
                    static_cast<float>(world::propertyNumber(o->properties, "height", 16.0));
        }
        std::vector<PrefabComponent> overrides = propertyOverrides(o->properties, tiled.path);
        PrefabComponent light{"Light", {}, tiled.path};
        const entt::meta_type meta = findComponent("Light");
        for (const world::Property& p : o->properties) {
            if (p.name.find('.') != std::string::npos) continue;
            if (!meta || !meta.data(entt::hashed_string{p.name.c_str()})) continue;
            if (auto v = fieldOf(p)) light.fields.push_back({p.name, *v});
        }
        for (auto it = overrides.begin(); it != overrides.end();) {
            if (it->type != "Light") {
                ++it;
                continue;
            }
            light.fields.insert(light.fields.end(), it->fields.begin(), it->fields.end());
            it = overrides.erase(it);
        }
        const Prefab base{tiled.path, {std::move(light)}};
        const entt::entity e = instantiate(scene, base, pos, ctx, overrides);
        scene.registry().emplace_or_replace<PersistentId>(e, PersistentId{mapId, o->id});
        out.entities.push_back(e);
    }

    // Segment layers: each edge of a polyline (or polygon) is a segment prop from the object's
    // prefab, its foot on the edge's first point (§4.6).
    for (const world::MapObject* o : tiled.objectsIn("Segment")) {
        if (o->cls.empty() || o->points.size() < 2) continue;
        const Prefab* prefab = prefabFor(o->cls);
        if (prefab == nullptr) continue;
        const bool closed = o->shape == world::ShapeKind::Polygon && o->points.size() > 2;
        const std::size_t edges = closed ? o->points.size() : o->points.size() - 1;
        std::vector<PrefabComponent> overrides = propertyOverrides(o->properties, tiled.path);
        for (std::size_t i = 0; i < edges; ++i) {
            const glm::vec2 a = o->points[i];
            const glm::vec2 b = o->points[(i + 1) % o->points.size()];
            glm::vec3 pos{a, o->pos.z};
            if (!o->hasZ) {
                const glm::ivec2 cell{static_cast<int>(std::floor(a.x / float(tiled.tileSize))),
                                      static_cast<int>(std::floor(a.y / float(tiled.tileSize)))};
                const auto z = scene.map().contains(cell)
                                   ? world::surfaceZ(scene.map(), cell, a, o->floor)
                                   : std::nullopt;
                pos.z = z.value_or(0.0f);
            }
            std::vector<PrefabComponent> edge = overrides;
            edge.push_back({"SegmentProp",
                            {{"b", FieldValue::ofList({double(b.x - a.x), double(b.y - a.y)})}},
                            tiled.path});
            const entt::entity e = instantiate(scene, *prefab, pos, ctx, edge);
            scene.registry().emplace_or_replace<PersistentId>(e, PersistentId{mapId, o->id});
            out.entities.push_back(e);
        }
    }
    return out;
}

} // namespace obskur::scene
