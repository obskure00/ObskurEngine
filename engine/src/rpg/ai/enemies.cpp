#include "rpg/ai/enemies.hpp"

#include "core/rng.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/items.hpp"
#include "rpg/state/world_state.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace obskur::rpg {

namespace {

// "slime 3, bat 1" → (id, weight), a missing weight is 1; false on a bad entry.
bool parseWeights(std::string_view text, std::vector<std::pair<std::string, double>>& out,
                  std::string* bad) {
    std::vector<std::pair<std::string, double>> list;
    if (!parseCost(text, list, bad)) {
        // parseCost wants amounts; allow bare ids by retrying entry by entry.
        list.clear();
        std::string_view rest = text;
        while (!rest.empty()) {
            const auto comma = rest.find(',');
            std::string_view entry = rest.substr(0, comma);
            rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
            while (!entry.empty() && entry.front() == ' ') entry.remove_prefix(1);
            while (!entry.empty() && entry.back() == ' ') entry.remove_suffix(1);
            if (entry.empty()) continue;
            if (entry.find(' ') == std::string_view::npos) {
                list.emplace_back(std::string(entry), 1.0);
                continue;
            }
            std::vector<std::pair<std::string, double>> one;
            if (!parseCost(entry, one, nullptr) || one.size() != 1) {
                if (bad != nullptr) *bad = std::string(entry);
                return false;
            }
            list.push_back(one[0]);
        }
    }
    for (const auto& [id, w] : list) {
        if (w <= 0.0) {
            if (bad != nullptr) *bad = id;
            return false;
        }
    }
    out = std::move(list);
    return true;
}

} // namespace

// --- records --------------------------------------------------------------------------------

void registerEnemyRecords(data::Records& records) {
    records.registerType<EnemyDef>("enemies");
    records.registerType<EncounterDef>("encounters");
}

std::optional<EnemyLibrary> EnemyLibrary::build(std::span<const EnemyDef> enemies,
                                                std::span<const EncounterDef> encounters,
                                                std::vector<std::string>* errors) {
    EnemyLibrary lib;
    bool ok = true;
    const auto fail = [&](const std::string& id, const std::string& why) {
        ok = false;
        if (errors) errors->push_back(std::format("{}: {}", id, why));
    };
    for (const EnemyDef& def : enemies) {
        Enemy e;
        e.def = def;
        std::string bad;
        if (!parseCost(def.stats, e.stats, &bad)) fail(def.id, std::format("bad stats '{}'", bad));
        // "0.5 brain_a, 0.2 brain_b"
        std::vector<std::pair<std::string, double>> pairs;
        std::string_view rest = def.phases;
        while (!rest.empty()) {
            const auto comma = rest.find(',');
            std::string_view entry = rest.substr(0, comma);
            rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
            while (!entry.empty() && entry.front() == ' ') entry.remove_prefix(1);
            while (!entry.empty() && entry.back() == ' ') entry.remove_suffix(1);
            if (entry.empty()) continue;
            const auto space = entry.find(' ');
            Phase p;
            const std::string_view number = entry.substr(0, space);
            char* end = nullptr;
            const std::string n(number);
            p.below = std::strtod(n.c_str(), &end);
            if (space == std::string_view::npos || end == n.c_str() || *end != '\0' ||
                p.below <= 0.0 || p.below >= 1.0) {
                fail(def.id, std::format("bad phase '{}'", entry));
                continue;
            }
            p.brain = std::string(entry.substr(space + 1));
            e.phases.push_back(std::move(p));
        }
        std::sort(e.phases.begin(), e.phases.end(),
                  [](const Phase& a, const Phase& b) { return a.below > b.below; });
        if (def.level < 1) fail(def.id, "level must be 1 or more");
        lib.enemies_[def.id] = std::move(e);
    }
    for (const EncounterDef& def : encounters) {
        Encounter enc;
        enc.def = def;
        std::string bad;
        if (!parseWeights(def.enemies, enc.enemies, &bad)) {
            fail(def.id, std::format("bad enemy entry '{}'", bad));
        }
        for (const auto& [id, w] : enc.enemies) {
            if (!lib.enemies_.contains(id)) fail(def.id, std::format("no enemy '{}'", id));
        }
        if (enc.enemies.empty()) fail(def.id, "no enemies");
        if (def.min < 0 || def.max < def.min) fail(def.id, "min and max do not make a range");
        lib.encounters_[def.id] = std::move(enc);
    }
    if (!ok) return std::nullopt;
    return lib;
}

std::optional<EnemyLibrary> EnemyLibrary::fromRecords(const data::Records& records,
                                                      std::vector<std::string>* errors) {
    std::vector<EnemyDef> enemies;
    for (const std::string& id : records.ids<EnemyDef>()) {
        enemies.push_back(*records.find<EnemyDef>(id));
    }
    std::vector<EncounterDef> encounters;
    for (const std::string& id : records.ids<EncounterDef>()) {
        encounters.push_back(*records.find<EncounterDef>(id));
    }
    return build(enemies, encounters, errors);
}

const EnemyLibrary::Enemy* EnemyLibrary::enemy(std::string_view id) const {
    const auto it = enemies_.find(id);
    return it == enemies_.end() ? nullptr : &it->second;
}

const EnemyLibrary::Encounter* EnemyLibrary::encounter(std::string_view id) const {
    const auto it = encounters_.find(id);
    return it == encounters_.end() ? nullptr : &it->second;
}

std::vector<std::string> EnemyLibrary::roll(const Encounter& e, Rng& rng) const {
    std::vector<std::string> out;
    double total = 0.0;
    for (const auto& [id, w] : e.enemies) total += w;
    if (total <= 0.0) return out;
    const int n = e.def.min + static_cast<int>(
                                  rng.below(static_cast<std::uint32_t>(e.def.max - e.def.min + 1)));
    for (int i = 0; i < n; ++i) {
        double r = rng.nextDouble() * total;
        std::string pick = e.enemies.back().first;
        for (const auto& [id, w] : e.enemies) {
            if (r < w) {
                pick = id;
                break;
            }
            r -= w;
        }
        out.push_back(std::move(pick));
    }
    return out;
}

void registerEnemyTypes() {
    scene::registerComponent<Enemy>();
    scene::registerComponent<Spawner>();
}

// --- EnemySystem ----------------------------------------------------------------------------

EnemySystem::EnemySystem(scene::Scene& scene, std::shared_ptr<const EnemyLibrary> library,
                         std::shared_ptr<const StatSheet> sheet,
                         std::shared_ptr<const ItemLibrary> items, WorldState* world)
    : scene_(&scene),
      library_(std::move(library)),
      sheet_(std::move(sheet)),
      items_(std::move(items)),
      world_(world) {
    registerEnemyTypes();
    scene.events().sink<Died>().connect<&EnemySystem::onDied>(*this);
    scene.events().sink<Damaged>().connect<&EnemySystem::onDamaged>(*this);
    scene.registry().on_destroy<Spawner>().connect<&EnemySystem::onSpawnerDestroyed>(*this);
    scene.systems().add(scene::Phase::Gameplay, "spawners",
                        [this](scene::SystemContext& ctx) { spawners(ctx); });
    scene.systems().add(scene::Phase::PostPhysics, "enemies",
                        [this](scene::SystemContext& ctx) { enemies(ctx); });
}

EnemySystem::~EnemySystem() {
    scene_->events().sink<Died>().disconnect<&EnemySystem::onDied>(*this);
    scene_->events().sink<Damaged>().disconnect<&EnemySystem::onDamaged>(*this);
    scene_->registry().on_destroy<Spawner>().disconnect<&EnemySystem::onSpawnerDestroyed>(*this);
    scene_->systems().remove("spawners");
    scene_->systems().remove("enemies");
}

void EnemySystem::onSpawnerDestroyed(entt::registry& reg, entt::entity e) {
    // The spawner's map is going away (a map change): its enemies go with it. The world state
    // already knows how many died, so the next visit spawns the rest again.
    const std::vector<entt::entity> alive = reg.get<Spawner>(e).alive;
    for (const entt::entity a : alive) {
        if (reg.valid(a) && a != e) reg.destroy(a);
    }
}

void EnemySystem::onDied(const Died& d) {
    died_.push_back(d.entity);
}

void EnemySystem::onDamaged(const Damaged& d) {
    auto& reg = scene_->registry();
    if (auto* e = reg.valid(d.target) ? reg.try_get<Enemy>(d.target) : nullptr) {
        e->lastAttacker = d.attacker;
    }
}

entt::entity EnemySystem::spawn(std::string_view id, glm::vec3 pos, int level) {
    const EnemyLibrary::Enemy* def = library_ ? library_->enemy(id) : nullptr;
    if (def == nullptr) return entt::null;
    auto& reg = scene_->registry();
    entt::entity e = entt::null;
    if (spawnPrefab && !def->def.prefab.empty()) e = spawnPrefab(def->def.prefab, pos);
    if (e == entt::null || !reg.valid(e)) e = scene_->spawn(pos);
    if (level <= 0) level = def->def.level;

    if (!reg.all_of<physics::Body>(e)) reg.emplace<physics::Body>(e);
    reg.emplace_or_replace<Faction>(e, def->def.faction);
    if (!reg.all_of<Hurtbox>(e)) reg.emplace<Hurtbox>(e);
    if (!reg.all_of<Perception>(e)) reg.emplace<Perception>(e);
    if (!reg.all_of<NavMover>(e)) reg.emplace<NavMover>(e);
    if (!def->def.brain.empty()) {
        Brain& b = reg.get_or_emplace<Brain>(e);
        b.def = def->def.brain;
    }
    if (sheet_) {
        StatBlock block(sheet_);
        block.setLevel(level);
        for (const auto& [stat, value] : def->stats) block.setBase(stat, value);
        for (const auto& [stat, value] : def->stats) block.setCurrent(stat, block.get(stat));
        if (block.has(def->def.healthStat)) {
            block.setCurrent(def->def.healthStat, block.get(def->def.healthStat));
        }
        reg.emplace_or_replace<Stats>(e, Stats{std::move(block)});
    }
    Enemy& enemy = reg.emplace_or_replace<Enemy>(e);
    enemy.def = std::string(id);
    enemy.level = level;
    if (def->def.boss) reg.emplace_or_replace<Boss>(e);
    if (configureActor) configureActor(e, *def);
    return e;
}

std::string EnemySystem::key(entt::entity spawner, std::string_view what) const {
    const auto* id = scene_->registry().try_get<scene::PersistentId>(spawner);
    if (id == nullptr) return {};
    return std::format("spawner.{}.{}.{}", id->map, id->object, what);
}

void EnemySystem::fill(scene::SystemContext& ctx, entt::entity e, Spawner& s, int count) {
    auto& reg = ctx.registry;
    const auto& t = reg.get<scene::Transform>(e);
    std::vector<std::string> ids;
    int level = s.level;
    if (!s.encounter.empty()) {
        if (const auto* enc = library_->encounter(s.encounter)) {
            ids = library_->roll(*enc, ctx.rng);
            if (enc->def.scaled) level = (partyLevel ? partyLevel() : 1) + enc->def.levelOffset;
        }
        if (static_cast<int>(ids.size()) > count) ids.resize(static_cast<std::size_t>(count));
    } else {
        ids.assign(static_cast<std::size_t>(std::max(count, 0)), s.enemy);
    }
    const std::size_t n = ids.size();
    for (std::size_t i = 0; i < n; ++i) {
        glm::vec3 pos{t.x, t.y, t.z};
        if (n > 1) {
            const float a =
                2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(n);
            pos.x += std::cos(a) * s.radius;
            pos.y += std::sin(a) * s.radius;
            if (const auto g = world::groundZ(scene_->map(), {pos.x, pos.y}, pos.z + 4.0f)) {
                pos.z = *g;
            }
        }
        const entt::entity enemy = spawn(ids[i], pos, level);
        if (enemy == entt::null) continue;
        reg.get<Enemy>(enemy).spawner = e;
        if (auto* b = reg.try_get<Brain>(enemy)) {
            b->home = {t.x, t.y, t.z};
            b->hasHome = true;
            if (s.leash > 0.0f) b->leash = s.leash;
        }
        s.alive.push_back(enemy);
    }
}

void EnemySystem::start(scene::SystemContext& ctx, entt::entity e, Spawner& s) {
    s.started = true;
    int count = s.encounter.empty() ? s.count : std::numeric_limits<int>::max();
    const std::string killedKey = key(e, "killed");
    if (world_ != nullptr && !killedKey.empty()) {
        const std::int64_t killed = world_->integer(killedKey);
        if (s.respawn == "never") {
            // An encounter whose enemies were all killed stays empty; a fixed count shrinks.
            if (!s.encounter.empty() && killed > 0) return;
            count = static_cast<int>(std::max<std::int64_t>(s.count - killed, 0));
        } else if (s.respawn == "time" && killed > 0) {
            const double since = world_->playSeconds() - world_->number(key(e, "time"));
            if (since >= s.respawnTime) {
                world_->erase(killedKey);
            } else {
                s.wait = static_cast<float>(s.respawnTime - since);
                if (!s.encounter.empty()) return;
                count = static_cast<int>(std::max<std::int64_t>(s.count - killed, 0));
            }
        }
    }
    fill(ctx, e, s, count);
}

void EnemySystem::spawners(scene::SystemContext& ctx) {
    if (!library_) return;
    auto& reg = ctx.registry;
    std::vector<entt::entity> list;
    for (const auto [e, s, t] : reg.view<Spawner, scene::Transform>().each()) list.push_back(e);
    for (const entt::entity e : list) {
        Spawner& s = reg.get<Spawner>(e);
        if (!s.started) {
            start(ctx, e, s);
            continue;
        }
        std::erase_if(s.alive, [&](entt::entity a) { return !reg.valid(a); });
        if (s.respawn == "time" && s.wait > 0.0f) {
            s.wait -= ctx.dt;
            if (s.wait <= 0.0f) {
                s.wait = 0.0f;
                const int missing = s.encounter.empty() ? s.count - static_cast<int>(s.alive.size())
                                                        : std::numeric_limits<int>::max();
                if (world_ != nullptr && !key(e, "killed").empty()) world_->erase(key(e, "killed"));
                if (missing > 0 && (s.encounter.empty() || s.alive.empty())) {
                    fill(ctx, e, s, missing);
                }
            }
        }
    }
}

void EnemySystem::enemies(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    std::vector<entt::entity> died;
    died.swap(died_);
    for (const entt::entity e : died) {
        if (!reg.valid(e)) continue;
        auto* enemy = reg.try_get<Enemy>(e);
        if (enemy == nullptr || enemy->defeated) continue;
        enemy->defeated = true;
        const EnemyLibrary::Enemy* def = library_ ? library_->enemy(enemy->def) : nullptr;
        const int xp = def != nullptr ? def->def.experience : 0;
        ctx.events.enqueue(EnemyDefeated{e, enemy->def, enemy->level, xp, enemy->lastAttacker});
        if (grantExperience && xp > 0) grantExperience(enemy->lastAttacker, xp);
        // Loot.
        if (def != nullptr && items_ && !def->def.loot.empty()) {
            const auto& t = reg.get<scene::Transform>(e);
            for (ItemStack& stack : items_->roll(def->def.loot, ctx.rng, enemy->level)) {
                spawnPickup(*scene_, {t.x, t.y, t.z}, std::move(stack), ctx.rng);
            }
        }
        // The spawner's count.
        const entt::entity sp = enemy->spawner;
        auto* s = reg.valid(sp) ? reg.try_get<Spawner>(sp) : nullptr;
        if (s == nullptr) continue;
        std::erase(s->alive, e);
        const std::string killedKey = key(sp, "killed");
        if (world_ != nullptr && !killedKey.empty() && s->respawn != "reentry") {
            world_->add(killedKey);
            if (s->respawn == "time") world_->set(key(sp, "time"), world_->playSeconds());
        }
        if (s->respawn == "time") {
            const bool waitAll = !s->encounter.empty();
            if (!waitAll || s->alive.empty()) s->wait = s->respawnTime;
        }
    }

    // Boss phases.
    for (const auto [e, boss, enemy, stats, brain] : reg.view<Boss, Enemy, Stats, Brain>().each()) {
        if (enemy.defeated) continue;
        const EnemyLibrary::Enemy* def = library_ ? library_->enemy(enemy.def) : nullptr;
        if (def == nullptr || !stats.block.has(def->def.healthStat)) continue;
        const double max = stats.block.get(def->def.healthStat);
        if (max <= 0.0) continue;
        const double frac = stats.block.current(def->def.healthStat) / max;
        while (boss.phase < static_cast<int>(def->phases.size()) &&
               frac <= def->phases[static_cast<std::size_t>(boss.phase)].below) {
            const auto& p = def->phases[static_cast<std::size_t>(boss.phase)];
            ++boss.phase;
            brain.def = p.brain;
            brain.state.clear(); // the new brain starts afresh (and fights at once on a target)
            ctx.events.enqueue(BossPhase{e, boss.phase, p.brain});
        }
    }
}

std::optional<BossBar> EnemySystem::bossBar() const {
    const auto& reg = scene_->registry();
    for (const auto [e, boss, enemy] : reg.view<Boss, Enemy>().each()) {
        if (enemy.defeated) continue;
        const auto* brain = reg.try_get<Brain>(e);
        if (brain == nullptr) continue;
        const BrainGroup g = stockGroup(brain->state);
        const auto* p = reg.try_get<Perception>(e);
        const bool engaged = g == BrainGroup::Alert || g == BrainGroup::Flee ||
                             (p != nullptr && p->target != entt::null && brain->state.empty());
        if (!engaged) continue;
        const EnemyLibrary::Enemy* def = library_ ? library_->enemy(enemy.def) : nullptr;
        BossBar bar;
        bar.entity = e;
        bar.name = def != nullptr ? (def->def.name.empty() ? def->def.id : def->def.name) : "";
        bar.phase = boss.phase;
        if (const auto* s = reg.try_get<Stats>(e);
            s != nullptr && def != nullptr && s->block.has(def->def.healthStat)) {
            const double max = s->block.get(def->def.healthStat);
            bar.fraction =
                max > 0.0 ? static_cast<float>(s->block.current(def->def.healthStat) / max) : 0.0f;
        }
        return bar;
    }
    return std::nullopt;
}

} // namespace obskur::rpg
