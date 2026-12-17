#pragma once

// Enemies, spawners and bosses (ARCHITECTURE.md §15.7, §13.1, roadmap M13.4).
//
// Enemy records (folder "enemies") say what an enemy is made of:
//
//     "slime": { "prefab": "prefabs/slime.json", "brain": "grunt", "faction": "monsters",
//                "level": 2, "stats": "hp 30, attack 6", "experience": 12, "loot": "slime" }
//
// A boss adds "boss": true, a name for its bar, and phases: health fractions with the brain
// it switches to ("0.5 golem_rage, 0.2 golem_last").
// Encounter records (folder "encounters") pick enemies by weight: { "enemies": "slime 3, bat 1",
// "min": 2, "max": 4, "levelOffset": 1, "scaled": true } (a scaled encounter's enemies take the
// party's level plus the offset).
//
// A Spawner (a Tiled object of class Spawner: "Spawner.enemy" or "Spawner.encounter",
// "Spawner.count", "Spawner.respawn") spawns its enemies around itself when the map starts,
// homes their brains there and may override their leash. Respawn rules:
//   never:   an enemy killed stays dead for good (the count killed is in the world state);
//   reentry: all come back whenever the map is entered again;
//   time:    they come back respawnTime seconds of play after the last one died (the time is
//            in the world state, so it holds across map changes).
// The world-state keys are "spawner.<map>.<object>.killed" and ".time" (§15.1). Destroying a
// spawner (its map unloading) destroys its living enemies too.
//
// On Died an enemy sends EnemyDefeated (experience, the last attacker), drops its loot table's
// roll as pickups, and counts against its spawner. grantExperience, when set, gives the
// experience (the party does it from M13.6).
// Bosses switch brains as their health passes each phase (BossPhase), and bossBar() reports the
// engaged boss (one whose brain is in combat) for the HUD.

#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec3.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur {
class Rng;
}
namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::rpg {

class ItemLibrary;
class StatSheet;
class WorldState;
struct Died;
struct Damaged;

struct EnemyDef {
    std::string id;
    std::string name;    // a string key or text (the boss bar)
    std::string prefab;  // a virtual path; empty: a bare actor
    std::string brain;   // a Brain record
    std::string faction = "monsters";
    int level = 1;
    std::string stats;   // base values: "hp 30, attack 6"
    int experience = 0;
    std::string loot;    // a loot table
    bool boss = false;
    std::string phases;  // "0.5 brain_a, 0.2 brain_b"
    std::string healthStat = "hp";
};
OBSKUR_RECORD(EnemyDef, id, name, prefab, brain, faction, level, stats, experience, loot, boss,
              phases, healthStat)

struct EncounterDef {
    std::string id;
    std::string enemies; // "slime 3, bat 1"
    int min = 1;
    int max = 1;
    int levelOffset = 0;
    bool scaled = false;
};
OBSKUR_RECORD(EncounterDef, id, enemies, min, max, levelOffset, scaled)

void registerEnemyRecords(data::Records& records); // folders "enemies" and "encounters"

class EnemyLibrary {
public:
    struct Phase {
        double below = 0.0; // health fraction
        std::string brain;
    };
    struct Enemy {
        EnemyDef def;
        std::vector<std::pair<std::string, double>> stats;
        std::vector<Phase> phases; // highest threshold first
    };
    struct Encounter {
        EncounterDef def;
        std::vector<std::pair<std::string, double>> enemies; // id, weight
    };
    // Errors are "id: why" (bad lists, unknown enemies in encounters, min > max).
    static std::optional<EnemyLibrary> build(std::span<const EnemyDef> enemies,
                                             std::span<const EncounterDef> encounters,
                                             std::vector<std::string>* errors = nullptr);
    static std::optional<EnemyLibrary> fromRecords(const data::Records& records,
                                                   std::vector<std::string>* errors = nullptr);
    const Enemy* enemy(std::string_view id) const;
    const Encounter* encounter(std::string_view id) const;
    // Rolls an encounter's enemies.
    std::vector<std::string> roll(const Encounter& e, Rng& rng) const;

private:
    std::map<std::string, Enemy, std::less<>> enemies_;
    std::map<std::string, Encounter, std::less<>> encounters_;
};

// Components.
struct Enemy {
    std::string def;
    int level = 1;
    // Runtime state.
    entt::entity spawner = entt::null;
    entt::entity lastAttacker = entt::null;
    bool defeated = false;
};
OBSKUR_COMPONENT(Enemy, def, level)

struct Spawner {
    std::string enemy;     // an Enemy record, or
    std::string encounter; // an Encounter record
    int count = 1;         // enemies (an encounter rolls its own)
    std::string respawn = "never"; // never, reentry or time
    float respawnTime = 60.0f;     // seconds, for "time"
    float leash = 0.0f;            // 0: the brain's own
    float radius = 16.0f;          // the ring they stand on
    int level = 0;                 // 0: the enemy's own
    // Runtime state.
    std::vector<entt::entity> alive;
    bool started = false;
    float wait = 0.0f; // seconds until a timed respawn
};
OBSKUR_COMPONENT(Spawner, enemy, encounter, count, respawn, respawnTime, leash, radius, level)

struct Boss {
    int phase = 0; // phases passed
};

// Events.
struct EnemyDefeated {
    entt::entity entity = entt::null;
    std::string enemy;
    int level = 1;
    int experience = 0;
    entt::entity killer = entt::null; // the last attacker
};
struct BossPhase {
    entt::entity entity = entt::null;
    int phase = 0; // 1 for the first switch
    std::string brain;
};

struct BossBar {
    entt::entity entity = entt::null;
    std::string name;
    float fraction = 1.0f; // health left
    int phase = 0;
};

void registerEnemyTypes(); // Enemy, Spawner

class EnemySystem {
public:
    // Adds "spawners" (Gameplay phase) and "enemies" (PostPhysics, after deaths are known).
    // sheet gives enemies their Stats; items rolls their loot; world keeps spawner state.
    // Any of them may be null.
    EnemySystem(scene::Scene& scene, std::shared_ptr<const EnemyLibrary> library,
                std::shared_ptr<const StatSheet> sheet = nullptr,
                std::shared_ptr<const ItemLibrary> items = nullptr, WorldState* world = nullptr);
    ~EnemySystem();
    EnemySystem(const EnemySystem&) = delete;
    EnemySystem& operator=(const EnemySystem&) = delete;

    // Spawns the prefab (the engine fills it in); without it enemies are bare actors.
    std::function<entt::entity(std::string_view prefab, glm::vec3 pos)> spawnPrefab;
    // Optional project setup after the enemy has received its definition and stats.
    std::function<void(entt::entity, const EnemyLibrary::Enemy&)> configureActor;
    // The party's level, for scaled encounters (1 when unset).
    std::function<int()> partyLevel;
    // Gives experience to the killer's side (the party, from M13.6).
    std::function<void(entt::entity killer, int experience)> grantExperience;

    // Spawns an enemy now (level 0: its own). entt::null for an unknown enemy.
    entt::entity spawn(std::string_view enemy, glm::vec3 pos, int level = 0);

    // The engaged boss for the HUD bar: alive, with a brain in combat; nothing otherwise.
    std::optional<BossBar> bossBar() const;

private:
    void onDied(const Died& d);
    void onSpawnerDestroyed(entt::registry& reg, entt::entity e);
    void onDamaged(const Damaged& d);
    void spawners(scene::SystemContext& ctx);
    void enemies(scene::SystemContext& ctx);
    void start(scene::SystemContext& ctx, entt::entity e, Spawner& s);
    void fill(scene::SystemContext& ctx, entt::entity e, Spawner& s, int count);
    std::string key(entt::entity spawner, std::string_view what) const;

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    std::shared_ptr<const EnemyLibrary> library_;
    std::shared_ptr<const StatSheet> sheet_;
    std::shared_ptr<const ItemLibrary> items_;
    WorldState* world_;
    std::vector<entt::entity> died_;
};

} // namespace obskur::rpg
