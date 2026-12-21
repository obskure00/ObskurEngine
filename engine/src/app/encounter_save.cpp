#include "app/encounter_save.hpp"

#include "app/engine.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/save/save.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace obskur {
namespace {
using Json = nlohmann::json;

// Check the same class and Tiled overrides before dismantling the current scene.
std::optional<rpg::Spawner> spawnerFor(const world::TiledMap& map, std::uint32_t object,
                                       const scene::MapSpawnDesc& desc) {
    const auto* source = map.object(object);
    if (!desc.assets || !source || source->layerClass != "Entities" || source->cls.empty() ||
        scene::isStoredOnlyClass(source->cls))
        return {};
    const auto file =
        (desc.prefabFolder.empty() ? "" : desc.prefabFolder + "/") + source->cls + ".json";
    const auto prefab = desc.assets->loadNow<scene::Prefab>(file);
    if (!prefab.ready()) return {};
    auto filtered = *prefab;
    auto fields = scene::propertyOverrides(source->properties, map.path);
    const auto other = [](const auto& c) { return c.type != "Spawner"; };
    std::erase_if(filtered.components, other);
    std::erase_if(fields, other);
    entt::registry reg;
    auto e = reg.create();
    scene::applyPrefab(reg, e, &filtered, fields, {});
    if (auto* spawner = reg.try_get<rpg::Spawner>(e)) return *spawner;
    return {};
}
} // namespace

Json saveEncounters(Engine& engine) {
    auto rows = Json::array();
    auto* actors = engine.projectActors();
    if (!actors) return rows;
    auto& reg = engine.scene().registry();
    for (auto [e, id, spawner] : reg.view<scene::PersistentId, rpg::Spawner>().each()) {
        if (!spawner.started) continue;
        auto alive = Json::array();
        for (auto a : spawner.alive) {
            if (!reg.valid(a)) continue;
            const auto& enemy = reg.get<rpg::Enemy>(a);
            if (enemy.defeated) continue;
            const auto* def = actors->definitions.enemies->enemy(enemy.def);
            const auto& t = reg.get<scene::Transform>(a);
            const auto* boss = reg.try_get<rpg::Boss>(a);
            const auto& hp = reg.get<rpg::Stats>(a).block;
            alive.push_back({{"enemy", enemy.def},
                             {"level", enemy.level},
                             {"position", {t.x, t.y, t.z}},
                             {"phase", boss ? boss->phase : 0},
                             {"health", def ? hp.current(def->def.healthStat) : 0.0}});
        }
        // Even an empty, started encounter matters. Re-rolling it would repeat rewards.
        rows.push_back({{"object", id.object},
                        {"enemy", spawner.enemy},
                        {"encounter", spawner.encounter},
                        {"wait", spawner.wait},
                        {"alive", std::move(alive)}});
    }
    return rows;
}

std::optional<Encounters> decodeEncounters(const Json& rows, const world::TiledMap& map,
                                           const scene::MapSpawnDesc& desc,
                                           const rpg::WorldState& state,
                                           const rpg::ProjectRuntime& runtime) {
    if (!rows.is_array() || (!rows.empty() && !runtime.enemies)) return {};
    Encounters out;
    const auto* delta = state.delta(scene::mapIdOf(map.path));
    for (const auto& row : rows) {
        const auto& raw = row.at("object");
        if (!raw.is_number_unsigned() || raw == 0 || raw.get<std::uint64_t>() > UINT32_MAX)
            return {};
        const auto object = raw.get<std::uint32_t>();
        if (out.contains(object) || (delta && delta->removed.contains(object))) return {};
        const auto source = spawnerFor(map, object, desc);
        if (!source || source->enemy != row.at("enemy").get<std::string>() ||
            source->encounter != row.at("encounter").get<std::string>())
            return {};
        const auto& list = row.at("alive");
        const auto* group = runtime.enemies->encounter(source->encounter);
        if ((!source->encounter.empty() && !group) || !list.is_array() ||
            (!group && !runtime.enemies->enemy(source->enemy)))
            return {};
        const auto count = group ? group->def.max : source->count;
        if (count < 0 || list.size() > static_cast<std::size_t>(count)) return {};
        auto& saved = out[object];
        if (!row.at("wait").is_number()) return {};
        const double wait = row.at("wait").get<double>();
        if (!std::isfinite(wait) || wait < 0 || wait > std::numeric_limits<float>::max()) return {};
        saved.wait = static_cast<float>(wait);
        for (const auto& member : list) {
            auto id = member.at("enemy").get<std::string>();
            const auto* def = runtime.enemies->enemy(id);
            const auto pos = rpg::savedPosition(member.at("position"));
            if (!def || !pos || (!group && id != source->enemy)) return {};
            if (group &&
                std::ranges::none_of(group->enemies, [&](const auto& p) { return p.first == id; }))
                return {};
            const auto& level = member.at("level");
            const auto& phase = member.at("phase");
            if (!level.is_number_unsigned() || level == 0 ||
                level.get<std::uint64_t>() > std::numeric_limits<int>::max() ||
                !phase.is_number_unsigned() || phase.get<std::uint64_t>() > def->phases.size() ||
                !member.at("health").is_number())
                return {};
            const double health = member.at("health").get<double>();
            if (!std::isfinite(health) || health < 0) return {};
            saved.alive.push_back({id, *pos, level.get<int>(), phase.get<int>(), health});
        }
    }
    return out;
}

void restoreEncounters(Engine& engine, const Encounters& encounters) {
    auto* actors = engine.projectActors();
    if (!actors || encounters.empty()) return;
    auto& reg = engine.scene().registry();
    for (auto e : engine.mapInstance().entities) {
        if (!reg.valid(e) || !reg.all_of<scene::PersistentId, rpg::Spawner>(e)) continue;
        const auto it = encounters.find(reg.get<scene::PersistentId>(e).object);
        if (it == encounters.end()) continue;
        auto& spawner = reg.get<rpg::Spawner>(e);
        spawner.started = true;
        spawner.wait = it->second.wait;
        const auto home = reg.get<scene::Transform>(e);
        for (const auto& member : it->second.alive) {
            const auto& def = *actors->definitions.enemies->enemy(member.enemy);
            const auto a = actors->enemies.spawn(member.enemy, member.position, member.level);
            reg.get<rpg::Enemy>(a).spawner = e;
            reg.get<rpg::Stats>(a).block.setCurrent(def.def.healthStat, member.health);
            if (auto* boss = reg.try_get<rpg::Boss>(a)) boss->phase = member.phase;
            if (auto* b = reg.try_get<rpg::Brain>(a)) {
                b->home = {home.x, home.y, home.z};
                b->hasHome = true;
                if (spawner.leash > 0) b->leash = spawner.leash;
                if (member.phase > 0)
                    b->def = def.phases[static_cast<std::size_t>(member.phase - 1)].brain;
            }
            spawner.alive.push_back(a);
        }
    }
}
} // namespace obskur
