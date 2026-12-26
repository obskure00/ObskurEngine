#pragma once

// Perception (ARCHITECTURE.md §15.7, roadmap M13.3): what an AI actor knows about its enemies.
//
// Sight: a hostile actor (by Faction, §15.6) is seen when it is within sightRange, inside the
// sight cone around the perceiver's facing (or within closeRange, whatever the facing), and a
// line of sight joins the perceiver's eyes to the target's head or middle. Lines of sight are
// height-aware: the terrain under the line (cliffs, plateaus), the decks of upper floors and
// collider walls block them, so a target that walks behind a cliff is lost.
// The nearest seen hostile becomes the `target`; its position is remembered (`lastKnown`) and,
// out of sight, forgotten after `memory` seconds.
//
// Hearing: Noise events (footsteps from Footsteps, hits in combat, anything game code sends) are
// heard within their radius times the perceiver's `hearing`; noises from friendly sources are
// ignored. The nearest one heard in a step is `noise`, with `heard` set for that step.
//
// Alert sharing: an actor that spots a target tells friendly perceivers within alertRadius that
// have none; they learn the target and its position without seeing it.
//
// Facing follows the body's velocity while it moves.

#include "sim/scene/reflect.hpp"
#include "sim/world/terrain_walls.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene
namespace obskur::world {
class TileMap;
}

namespace obskur::rpg {

class FactionTable;
struct Hit;

struct Perception {
    float sightRange = 112.0f;
    float sightAngle = 120.0f; // degrees, the whole cone
    float closeRange = 16.0f;  // sensed all round
    float eyeHeight = 20.0f;
    float hearing = 1.0f; // multiplies noise radii
    float memory = 6.0f;  // seconds a target out of sight is remembered
    float alertRadius = 80.0f;
    bool shareAlerts = true;

    // Runtime state (not saved in prefabs).
    glm::vec2 facing{0.0f, 1.0f};
    entt::entity target = entt::null;
    bool sees = false;        // the target is in sight this step
    bool hasLastKnown = false;
    glm::vec3 lastKnown{0.0f};
    float sinceSeen = 0.0f;   // seconds since the target was last seen
    bool alerted = false;     // the target came from an ally's alert
    bool heard = false;       // a noise was heard this step
    glm::vec3 noise{0.0f};
    entt::entity noiseSource = entt::null; // only valid while heard is true
    // A combat controller can retain its current target during pursuit.
    // Normal sight, memory, faction and death rules still apply. The
    // default remains nearest visible hostile. Neither field is serialized.
    bool holdTarget = false;
};
OBSKUR_COMPONENT(Perception, sightRange, sightAngle, closeRange, eyeHeight, hearing, memory,
                 alertRadius, shareAlerts)

// Footstep noises while the body walks on the ground.
struct Footsteps {
    float interval = 0.35f; // seconds between steps
    float radius = 56.0f;
    float timer = 0.0f;
};
OBSKUR_COMPONENT(Footsteps, interval, radius)

// Events.
struct Noise {
    glm::vec3 position{0.0f};
    float radius = 64.0f;
    entt::entity source = entt::null;
    std::string kind; // "footstep", "combat", ...
};
struct Spotted { // a perceiver saw a target it had not been seeing
    entt::entity perceiver = entt::null;
    entt::entity target = entt::null;
};
struct LostSight { // the target went out of sight
    entt::entity perceiver = entt::null;
    entt::entity target = entt::null;
};
struct Alerted { // an ally passed a target on
    entt::entity perceiver = entt::null;
    entt::entity target = entt::null;
    entt::entity by = entt::null;
};

// Whether the straight line from `from` to `to` is clear of the terrain (floor 0 is solid up to
// its surface), upper-floor decks and collider walls.
bool lineOfSight(const world::TileMap& map, std::span<const world::WallSegment> colliders,
                 glm::vec3 from, glm::vec3 to);

void registerPerceptionTypes(); // Perception, Footsteps

class PerceptionSystem {
public:
    // Adds "footsteps" (PostPhysics) and "perception" (Ai). Without a faction table every faction
    // is hostile to all others.
    PerceptionSystem(scene::Scene& scene, std::shared_ptr<const FactionTable> factions);
    ~PerceptionSystem();
    PerceptionSystem(const PerceptionSystem&) = delete;
    PerceptionSystem& operator=(const PerceptionSystem&) = delete;

    // The map's collider walls, which block sight like terrain.
    void setColliders(std::vector<world::WallSegment> colliders) {
        colliders_ = std::move(colliders);
    }
    // Whether a sees b now (range, cone and line of sight), whatever its faction.
    bool canSee(entt::entity a, entt::entity b) const;

private:
    void onNoise(const Noise& n) { noises_.push_back(n); }
    void onHit(const Hit& hit);
    void footsteps(scene::SystemContext& ctx);
    void update(scene::SystemContext& ctx);
    bool friendly(entt::entity a, entt::entity b) const;
    bool hostile(entt::entity a, entt::entity b) const;

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    std::shared_ptr<const FactionTable> factions_;
    std::vector<world::WallSegment> colliders_;
    std::vector<Noise> noises_;
};

} // namespace obskur::rpg
