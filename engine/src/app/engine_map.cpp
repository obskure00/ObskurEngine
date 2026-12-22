// Maps and assets on disk: the terrain, Tiled maps and their reloads, hot reload, the console,
// shaders, environments, prefabs and palettes. Split from engine.cpp.

#include "app/engine.hpp"
#include "app/engine_mounts.hpp"
#include "app/engine_schedules.hpp"
#include "core/profile.hpp"
#include "rpg/shops/shops.hpp"
#include "sim/data/records.hpp"

#include "core/log.hpp"
#include "render/atlas.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/stats/skills.hpp"

#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace obskur {

namespace {
// Physics, pathfinding and Tiled points stay in logical units. Only geometry and
// the matching shadow heightfield use the denser texel grid.
void copyCell(const world::TileMap& from, world::TileMap& to, glm::ivec2 cell) {
    for (int f = 0; f < std::min(from.floorCount(), to.floorCount()); ++f) {
        to.setLevel(cell, from.level(cell, f), f);
        to.setShape(cell, from.shape(cell, f), f);
        to.setTerrain(cell, from.terrain(cell, f), f);
        to.setTopTile(cell, from.topTile(cell, f), f);
        for (bool south : {true, false})
            to.setFaceTile(cell, south, from.faceTile(cell, south, f), f);
    }
}
world::TileMap artMap(const world::TileMap& map, int density) {
    world::TileMap art({.tileSize = map.tileSize() * density,
                        .levelHeight = map.levelHeight() * density,
                        .size = map.size(),
                        .chunkSize = map.chunkSize(),
                        .floors = map.floorCount()});
    for (int y = 0; y < map.height(); ++y)
        for (int x = 0; x < map.width(); ++x) copyCell(map, art, {x, y});
    for (auto decor : map.decor()) {
        decor.zOffset *= float(density);
        art.addDecor(decor);
    }
    for (auto cover : map.cover()) art.addCover(cover);
    return art;
}
} // namespace
void Engine::setTerrain(world::TileMap map, world::TerrainStyle style,
                        std::vector<render::AtlasRegion> tiles) {
    scene_->setMap(map); // the same map collides (§8.1)
    logicalTerrain_.reset();
    if (worldLayout_.artPixelsPerUnit > 1) {
        logicalTerrain_.emplace(std::move(map));
        map = artMap(*logicalTerrain_, worldLayout_.artPixelsPerUnit);
    }
    heightfield_->setTerrain(map); // and casts shadows (§9.8)
    terrain_.set(*batcher_, std::move(map), std::move(style), std::move(tiles));
}

bool Engine::loadMap(std::string_view path, scene::MapSpawnDesc desc) {
    OBSKUR_ZONE("Load map");
    assets::Handle<world::TiledMap> handle = assets_->loadNow<world::TiledMap>(path);
    if (handle.state() != assets::AssetState::Ready) return false;
    if (!mountsCanTravel(scene_->registry(), *handle)) return false;
    if (desc.assets == nullptr) desc.assets = assets_.get();
    cancelPreparedTravel();
    mapDesc_ = desc;
    mapAsset_ = std::move(handle);
    // Map regions are private to the outgoing terrain. The incoming map
    // can use the same storage even when tile IDs or tilesets differ.
    for (auto& slot : mapRegions_) atlas_->release(slot);
    mapRegions_.clear();
    applyMap(false);
    return true;
}

void Engine::applyMap(bool reload) {
    OBSKUR_ZONE("Apply map");
    const world::TiledMap& tiled = *mapAsset_;
    world::BuiltMap built = world::buildTileMap(tiled);
    world::TerrainStyle style = scene::terrainStyleOf(tiled);
    style.terrainSeed = mapDesc_.terrainSeed;
    // Tiles keep their atlas regions across reloads when the new pixels fit (§9.4).
    std::vector<render::AtlasRegion> regions(tiled.tiles.size());
    for (const world::TileId id : scene::drawnTiles(tiled, style)) {
        const assets::Image image = scene::tileImage(tiled, id);
        if (image.width <= 0 || image.height <= 0) continue;
        std::optional<render::AtlasRegion> placed;
        if (id < mapRegions_.size() && mapRegions_[id].size.x > 0) {
            placed = atlas_->replace(mapRegions_[id], image);
            if (placed) mapRegions_[id] = {}; // ownership moves into regions
        }
        if (!placed) placed = atlas_->add(image);
        if (placed) {
            regions[id] = *placed;
        } else {
            log::warn("{}: tile {} does not fit the atlas", tiled.path, id);
        }
    }
    // A reload can remove tiles or outgrow the previous capacity.
    for (auto& slot : mapRegions_) atlas_->release(slot);
    mapRegions_ = regions;

    // Entities of the previous version go first, then the new terrain, its walls and objects.
    // On a reload, objects that are still in the map keep where they are now (the hero walking
    // around while the map is edited), matched by their persistent id.
    std::vector<std::pair<scene::PersistentId, glm::vec3>> kept;
    for (const entt::entity e : mapInstance_.entities) {
        if (!scene_->registry().valid(e)) continue;
        // Party members travel with the party (M13.6): taken off the map, not destroyed.
        if ((!reload || projectActors()) && scene_->registry().all_of<rpg::PartyMember>(e)) {
            world_.takeFromMap(scene_->registry(), e);
            continue;
        }
        if (reload) {
            const auto* id = scene_->registry().try_get<scene::PersistentId>(e);
            const auto* t = scene_->registry().try_get<scene::Transform>(e);
            if (id && t && !scene_->registry().all_of<scene::SegmentProp>(e)) {
                kept.emplace_back(*id, glm::vec3(t->x, t->y, t->z));
            }
        }
        scene_->registry().destroy(e);
    }
    // A carried member owns its stable key even when another region authors a copy.
    std::set<std::string> partyKeys;
    auto& registry = scene_->registry();
    for (auto [e, member] : registry.view<rpg::PartyMember>().each())
        if (!member.key.empty()) partyKeys.insert(member.key);
    mapInstance_ = {};
    syncMounts(*this);
    minimapDirty_ = true;
    setTerrain(std::move(built.map), std::move(style), std::move(regions));
    mapInstance_ = scene::instantiateMap(*scene_, tiled, built.colliders, mapDesc_);
    for (const entt::entity e : mapInstance_.entities) {
        const auto* id = scene_->registry().try_get<scene::PersistentId>(e);
        if (id == nullptr) continue;
        for (const auto& [old, pos] : kept) {
            if (old.map == id->map && old.object == id->object) {
                scene_->teleport(e, pos);
                break;
            }
        }
    }
    // The world state's record of this map (§15.1): objects removed for good stay gone, changed
    // fields keep their values, persistent spawns come back.
    const std::uint32_t mapId = scene::mapIdOf(tiled.path);
    const scene::PrefabContext ctx{.assets = assets_.get(), .keep = nullptr};
    world_.applyDelta(*scene_, mapId, ctx);
    std::erase_if(mapInstance_.entities,
                  [this](entt::entity e) { return !scene_->registry().valid(e); });
    if (const rpg::MapDelta* delta = world_.delta(mapId)) {
        for (const auto& spawn : delta->spawned) {
            std::string why;
            const entt::entity e = spawnPrefab(spawn.prefab, spawn.pos, &why);
            if (e == entt::null) {
                log::error("{}: {}", tiled.path, why);
                continue;
            }
            mapInstance_.entities.push_back(e);
        }
    }
    std::erase_if(mapInstance_.entities, [&](entt::entity e) {
        const auto* member = registry.try_get<rpg::PartyMember>(e);
        if (!member || member->key.empty() || partyKeys.insert(member->key).second) return false;
        registry.destroy(e);
        return true;
    });
    if (auto* actors = projectActors()) actors->rebuild(scene::colliderWalls(built.colliders));
    if (!records().ids<rpg::ShopDef>().empty() && !reload) world_.add("clock.visit");
    if (reload) {
        syncRegionalNpcs(*this, mapInstance_);
        log::info("{}: map reloaded", tiled.path);
    } else {
        applyMapInfo();
        updateSchedules(true);
    }
}

namespace {
// A syntactically valid edit can still orphan a live actor or invalidate its loadout.
std::optional<std::string> checkActiveRecords(const rpg::ProjectRuntime& next,
                                              const data::Records& candidate, entt::registry& reg,
                                              const assets::Vfs& vfs) {
    for (auto [e, stats] : reg.view<rpg::Stats>().each()) {
        const auto* old = stats.block.sheet();
        if (!old || !next.stats) continue;
        if (next.skills && !next.skills->available(stats.block))
            return "systems.skills: incompatible live purchases";
        for (std::size_t i = 0; i < old->size(); ++i) {
            const auto& def = old->def(i);
            const auto at = next.stats->index(def.id);
            if (at == rpg::StatSheet::kNone || next.stats->def(at).resource != def.resource)
                return "cannot remove or change active stat " + def.id;
        }
    }
    if (next.statuses) {
        for (auto [e, statuses] : reg.view<rpg::Statuses>().each())
            for (const auto& effect : statuses.effects.active())
                if (!next.statuses->find(effect.effect->def.id))
                    return "missing active status " + effect.effect->def.id;
    }
    for (auto [e, gear] : reg.view<rpg::Equipment>().each())
        for (const auto& [slot, id] : gear.items) {
            if (id.empty()) continue;
            const auto* item = candidate.find<rpg::ItemDef>(id);
            if (!item || item->slot != slot) return "missing or incompatible equipped item " + id;
        }
    for (auto [e, bag] : reg.view<rpg::Inventory>().each())
        if (auto issue = bag.checkRecords(candidate)) return issue;
    if (next.abilities) {
        for (auto [e, slots] : reg.view<rpg::Abilities>().each()) {
            if (auto issue = next.checkBindings(slots.known, slots.bindings)) return issue;
            for (const auto& cd : slots.cooldowns)
                if (!next.abilities->find(cd.first)) return "missing cooldown ability " + cd.first;
        }
        for (auto [e, projectile] : reg.view<rpg::Projectile>().each())
            if (!next.abilities->projectile(projectile.def))
                return "missing active projectile " + projectile.def;
        for (auto [e, faction] : reg.view<rpg::Faction>().each())
            if (!faction.id.empty() && !candidate.find<rpg::FactionDef>(faction.id))
                return "missing faction " + faction.id;
        for (const auto& id : candidate.ids<rpg::ProjectileDef>()) {
            const auto& file = next.abilities->projectile(id)->prefab;
            if (!file.empty() && !vfs.exists(file)) return "missing projectile prefab " + file;
        }
    }
    if (next.enemies) {
        for (auto [e, enemy] : reg.view<rpg::Enemy>().each())
            if (!next.enemies->enemy(enemy.def)) return "missing live enemy " + enemy.def;
        for (auto [e, brain] : reg.view<rpg::Brain>().each())
            if (!brain.def.empty() && !next.brains->find(brain.def))
                return "missing active brain " + brain.def;
        for (auto [e, spawn] : reg.view<rpg::Spawner>().each()) {
            if (!spawn.enemy.empty() && !next.enemies->enemy(spawn.enemy))
                return "missing enemy " + spawn.enemy;
            if (!spawn.encounter.empty() && !next.enemies->encounter(spawn.encounter))
                return "missing encounter " + spawn.encounter;
        }
        for (const auto& id : candidate.ids<rpg::EnemyDef>()) {
            const auto& file = next.enemies->enemy(id)->def.prefab;
            if (!file.empty() && !vfs.exists(file)) return "missing enemy prefab " + file;
        }
    }
    return std::nullopt;
}
} // namespace

std::size_t Engine::pollHotReload() {
    std::size_t changed = assets_->pollChanges().size();
    if (pollHud()) ++changed;
    // Shaders: a file under shaders/ in the asset folders overrides the built-in source.
    std::map<std::string, std::int64_t> stamps;
    for (const std::string& file : batcher_->shaderFiles()) {
        stamps[file] = assets_->vfs().modifiedTime("shaders/" + file).value_or(-1);
    }
    if (shaderStamps_.empty()) {
        shaderStamps_ = stamps; // the first poll records the starting point
        if (std::any_of(stamps.begin(), stamps.end(),
                        [](const auto& s) { return s.second >= 0; })) {
            reloadShaders();
            ++changed;
        }
    } else if (stamps != shaderStamps_) {
        shaderStamps_ = stamps;
        reloadShaders();
        ++changed;
    }
    syncStrings();
    changed += strings_.reloadChanged(assets_->vfs()).size();
    std::optional<rpg::ProjectRuntime> next;
    data::Records::ValidateReload validate;
    if (projectSystems_.usesRecords()) {
        validate = [&](const data::Records& candidate,
                       const std::vector<std::string>&) -> std::optional<std::string> {
            std::string why;
            next = rpg::ProjectRuntime::build(projectSystems_, candidate, why);
            if (!next) return why;
            if (next->crafting && !next->crafting->compatible(world_))
                return "systems.crafting: incompatible gathering state";
            if (next->reputation && !next->reputation->compatible(world_))
                return "systems.reputation: incompatible campaign standing";
            return checkActiveRecords(*next, candidate, scene_->registry(), assets_->vfs());
        };
    }
    auto updated = records_.reloadChanged(assets_->vfs(), assets_.get(), validate);
    if (!updated.empty() && next) {
        skills_ = next->skills;
        crafting_ = next->crafting;
        reputation_ = next->reputation;
        if (reputation_) {
            reputation_->initialize(world_);
            standingsChanged_ = true;
        }
    }
    if (!updated.empty() && projectCombat_ && next) {
        projectCombat_->replaceDefinitions(*next);
        hud_.abilities = next->abilities.get();
    }
    changed += updated.size();
    if (flow_ && !updated.empty()) flow_->reloadItems();
#if OBSKUR_SCRIPTING
    if (scripts_) changed += scripts_->reloadChanged();
#endif
    return changed;
}

bool Engine::runConsoleLine(std::string_view line) {
    log::info("> {}", line);
#if OBSKUR_EDITOR
    if (line.starts_with("/")) return playtest_.command(*this, line);
#endif
#if OBSKUR_SCRIPTING
    if (!scripts_) return false;
    std::string out;
    const bool ok = scripts_->repl(line, &out);
    if (!out.empty()) {
        if (ok) {
            log::info("{}", out);
        } else {
            log::error("{}", out);
        }
    }
    return ok;
#else
    log::error("no Lua in this build");
    return false;
#endif
}

bool Engine::reloadShaders() {
    const assets::Vfs& vfs = assets_->vfs();
    const gfx::ShaderLoader override = [&vfs](std::string_view path) {
        const std::string file = "shaders/" + std::string(path);
        return vfs.exists(file) ? vfs.readText(file) : std::nullopt;
    };
    std::string error;
    if (!batcher_->reloadShaders(override, &error)) {
        log::error("shaders: reload failed; keeping the current programs:\n{}", error);
        return false;
    }
    log::info("shaders: reloaded");
    return true;
}

void Engine::terrainCellChanged(glm::ivec2 cell) {
    minimapDirty_ = true;
    const auto* map = terrainMap();
    auto& sim = scene_->mapForEdit();
    if (map == nullptr || !map->contains(cell) || !sim.contains(cell)) return;
    if (logicalTerrain_) copyCell(*map, *terrain_.map(), cell);
    terrain_.rebuildAround(*batcher_, cell);
    copyCell(*map, sim, cell);
    scene_->mapCellChanged(cell);
    heightfield_->terrainChanged(*terrain_.map(), cell);
}
bool Engine::loadEnvironment(std::string_view path, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return false;
    }
    std::string why;
    const auto env = scene::environmentFromJson(*text, &why, &scene_->environment());
    if (!env) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return false;
    }
    scene_->environment() = *env;
    scene::applyCycle(scene_->environment());
    scene_->updateZones();
    environmentPath_ = std::string(path);
    return true;
}

bool Engine::writeAssetText(std::string_view path, std::string_view text, std::string* error) {
    const auto fail = [&](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    if (path.empty()) return fail("no path");
    std::filesystem::path real;
    if (const auto existing = assets_->vfs().resolve(path)) {
        real = *existing;
    } else if (!assets_->vfs().mounts().empty()) {
        real = assets_->vfs().mounts().back() / std::filesystem::path(std::string(path));
    } else {
        return fail("no asset folder is mounted");
    }
    std::error_code ec;
    std::filesystem::create_directories(real.parent_path(), ec);
    std::ofstream out(real, std::ios::binary | std::ios::trunc);
    if (!out) return fail(std::format("cannot write {}", real.string()));
    out << text;
    if (!out) return fail(std::format("cannot write {}", real.string()));
    log::info("saved {}", real.string());
    return true;
}

bool Engine::saveEnvironment(std::string_view path, std::string* error) {
    const std::string target = path.empty() ? environmentPath_ : std::string(path);
    if (target.empty()) {
        if (error != nullptr) *error = "no preset loaded: give a path";
        return false;
    }
    if (!writeAssetText(target, scene::environmentToJson(scene_->environment()), error))
        return false;
    environmentPath_ = target;
    return true;
}

entt::entity Engine::spawnPrefab(std::string_view path, glm::vec3 pos, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return entt::null;
    }
    std::string why;
    const auto prefab = scene::parsePrefab(*text, path, &why);
    if (!prefab) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return entt::null;
    }
    const entt::entity e =
        scene::instantiate(*scene_, *prefab, pos, {.assets = assets_.get(), .keep = nullptr});
    if (!scene_->registry().all_of<scene::Name>(e)) {
        std::string name = std::filesystem::path(std::string(path)).stem().string();
        scene_->registry().emplace<scene::Name>(e, scene::Name{std::move(name)});
    }
    return e;
}

bool Engine::savePrefab(entt::entity e, std::string_view path, std::string* error) {
    if (!scene_->registry().valid(e)) {
        if (error != nullptr) *error = "no such entity";
        return false;
    }
    const scene::Prefab prefab =
        scene::prefabFromEntity(scene_->registry(), e, path, assets_.get());
    return writeAssetText(path, scene::prefabToJson(prefab), error);
}

bool Engine::setPalette(const assets::Palette& palette, float dither) {
    if (palette.colors.empty() || palette.colors.size() > assets::kMaxPaletteColors) return false;
    paletteLut_->build(palette);
    paletteOn_ = true;
    paletteDither_ = dither;
    return true;
}

bool Engine::loadPalette(std::string_view path, float dither, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return false;
    }
    std::string why;
    const auto palette = assets::parsePalette(path, *text, &why);
    if (!palette) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return false;
    }
    return setPalette(*palette, dither);
}

} // namespace obskur
