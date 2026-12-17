#pragma once

// AI brains (ARCHITECTURE.md §15.7, §7.3, roadmap M13.3): data-defined hierarchical state
// machines that run in the `ai` phase after perception.
//
// A Brain record (folder "brains") picks the stock states and tunes them:
//
//     "grunt": { "calm": "patrol", "combat": "chase", "abilities": "slash 3, bolt 1",
//                "ranges": "slash 0-20, bolt 40-120", "strafeTime": 0.8, "fleeBelow": 0.2,
//                "leash": 200 }
//
// States come in groups, and a group's transitions apply to every state in it (the hierarchy):
//
//   calm:  idle (stands), wander (random walks around home, pausing), patrol (walks the
//          Brain's waypoints in a loop), guard (holds its home spot, walking back when pushed),
//          follow (leaves walking to the actor's Follower; M13.6).
//          → `combat` state on a target (seen, or passed on by an ally);
//          → investigate on a heard noise.
//   alert: chase (paths to the target; attack when in sight and in range of an ability),
//          attack (uses an ability picked by range and weight, then strafes or chases),
//          strafe (side-steps round the target for strafeTime), investigate (goes to the last
//          known position or the noise and looks around for searchTime).
//          → return when further than `leash` from home; chase or strafe → investigate when
//          the target is lost; investigate → the combat state on a target, → return when the
//          search ends.
//   return: paths home, ignoring targets; → the calm state on arrival.
//   flee:  runs away from the target while health is under fleeBelow; → return when out of
//          its sight range or the target is gone. Entered from any state but dead.
//   dead:  entered when the actor has Dead; stops everything.
//
// Custom states are added with BrainSystem::addState (C++ or Lua tables through the script
// API): enter, update and exit callbacks and the group whose transitions they inherit. update
// returns the next state's name, or nothing to stay.
//
// An actor with a Follower (a party member, M13.6) has its leader as home: it leashes to the
// leader and returns to it, and its Follower only steers while the brain is in "follow".
//
// Brains move through NavMover paths requested from a PathService over the navigation grid,
// and attack through the AbilitySystem when one is given (otherwise they send BrainAttack).

#include "rpg/ai/pathfinding.hpp"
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

namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::rpg {

class AbilitySystem;

struct BrainDef {
    std::string id;
    std::string calm = "idle";     // idle, wander, patrol, guard or a custom state
    std::string combat = "chase";  // the state on a target; "none" ignores targets
    std::string abilities;         // "slash 3, bolt 1": ids and weights
    std::string ranges;            // "slash 0-20, bolt 40-120": xy distances each one fits
    double attackRange = 20.0;     // for abilities without a range
    double strafeTime = 0.6;       // seconds after an attack; 0 goes straight back to chase
    double fleeBelow = 0.0;        // health fraction; 0 never flees
    std::string healthStat = "hp";
    double leash = 240.0;          // distance from home that sends it back
    double wanderRadius = 48.0;
    double wanderPause = 1.5;
    double searchTime = 2.0;
    double repath = 12.0;          // a chased target moving this far asks for a new path
};
OBSKUR_RECORD(BrainDef, id, calm, combat, abilities, ranges, attackRange, strafeTime, fleeBelow,
              healthStat, leash, wanderRadius, wanderPause, searchTime, repath)

void registerBrainRecords(data::Records& records); // folder "brains"

class BrainLibrary {
public:
    struct Attack {
        std::string ability;
        double weight = 1.0;
        double minRange = 0.0;
        double maxRange = 0.0;
    };
    struct Brain {
        BrainDef def;
        std::vector<Attack> attacks;
    };
    // Errors are "id: why" (a bad weight or range list, a range for an ability not listed).
    static std::optional<BrainLibrary> build(std::span<const BrainDef> defs,
                                             std::vector<std::string>* errors = nullptr);
    static std::optional<BrainLibrary> fromRecords(const data::Records& records,
                                                   std::vector<std::string>* errors = nullptr);
    const Brain* find(std::string_view id) const;

private:
    std::map<std::string, Brain, std::less<>> brains_;
};

enum class BrainGroup : std::uint8_t { Calm, Alert, Return, Flee, Dead, None };

// The group of a stock state (None for an unknown name).
BrainGroup stockGroup(std::string_view state);

// Component.
struct Brain {
    std::string def;    // a Brain record id
    std::string patrol; // waypoints "x y z; x y z" (z optional) for the patrol state
    float leash = 0.0f; // 0: the record's

    // Runtime state (not saved in prefabs).
    std::string state;
    float stateTime = 0.0f; // seconds in the current state
    glm::vec3 home{0.0f};
    bool hasHome = false;
    std::size_t patrolIndex = 0;
    float timer = 0.0f;
    glm::vec3 goal{0.0f};   // where it is walking
    glm::vec3 search{0.0f}; // where investigate looks
    bool moving = false;
    PathRequestId request = 0;
    std::string ability; // the ability attack used
    float strafeSide = 1.0f;
};
OBSKUR_COMPONENT(Brain, def, patrol, leash)

// Events.
struct BrainChanged {
    entt::entity entity = entt::null;
    std::string from;
    std::string to;
};
struct BrainAttack { // sent when there is no AbilitySystem
    entt::entity entity = entt::null;
    entt::entity target = entt::null;
    std::string ability;
};

void registerBrainTypes(); // Brain

class BrainSystem;

// What a custom state sees.
struct BrainContext {
    BrainSystem& system;
    scene::SystemContext& ctx;
    entt::entity entity;
    Brain& brain;
    const BrainLibrary::Brain& def;
};

struct CustomState {
    BrainGroup group = BrainGroup::Alert; // whose transitions apply
    std::function<void(BrainContext&)> enter;
    std::function<std::optional<std::string>(BrainContext&)> update;
    std::function<void(BrainContext&)> exit;
};

class BrainSystem {
public:
    // Adds "brains" to the Ai phase (add it after the PerceptionSystem). The grid may be null
    // until a map is loaded; then brains do not move.
    BrainSystem(scene::Scene& scene, std::shared_ptr<const BrainLibrary> library,
                std::shared_ptr<const NavGrid> grid, AbilitySystem* abilities = nullptr);
    ~BrainSystem();
    BrainSystem(const BrainSystem&) = delete;
    BrainSystem& operator=(const BrainSystem&) = delete;

    // A new grid (another map, or an edit): pending paths are asked again.
    void setGrid(std::shared_ptr<const NavGrid> grid);
    const NavGrid* grid() const { return grid_.get(); }
    PathService* paths() { return paths_.get(); }

    void addState(std::string name, CustomState state);
    void removeState(std::string_view name);
    bool hasState(std::string_view name) const;

    // Switches the brain now (runs exit and enter, sends BrainChanged).
    void change(scene::SystemContext& ctx, entt::entity e, Brain& brain, std::string_view to);
    // Walks the actor to a point by a requested path; repeated calls with the same goal are free.
    void moveTo(entt::entity e, Brain& brain, glm::vec3 goal);
    void stop(entt::entity e, Brain& brain);
    // Whether the walk to brain.goal has ended (arrived, or no path).
    bool arrived(entt::entity e, const Brain& brain) const;

private:
    void update(scene::SystemContext& ctx);
    void think(scene::SystemContext& ctx, entt::entity e, Brain& brain,
               const BrainLibrary::Brain& def);
    void runState(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                  const BrainLibrary::Brain& def);
    BrainGroup groupOf(std::string_view state) const;
    void deliverPaths();
    bool startAttack(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                     const BrainLibrary::Brain& def, float distance);

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    std::shared_ptr<const BrainLibrary> library_;
    std::shared_ptr<const NavGrid> grid_;
    std::unique_ptr<PathService> paths_;
    AbilitySystem* abilities_;
    std::map<std::string, CustomState, std::less<>> custom_;
};

} // namespace obskur::rpg
