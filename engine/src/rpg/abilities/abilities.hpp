#pragma once

// Abilities and projectiles (ARCHITECTURE.md §15.6, roadmap M12.8).
//
// An Ability record has a cost in resource stats ("mp 10, stamina 5"), a cooldown and three
// phases, startup, active and recovery. When the ability names a clip and the caster's sheet
// has it, the clip plays; its frame events `ability:active` and `ability:recovery` start those
// phases, and the clip's `hitbox:on`/`hitbox:off` events open and close the swing (M12.6).
// Without a clip, or when the clip has no ability events, the phases follow the startup, active
// and recovery times. The effects run when the active phase starts:
//   - hitbox: opens a swing for the active phase, unless the clip's events drive the swing;
//   - projectile: launches the `projectile` record forward (or, for an arcing one, to land
//     `range` units ahead);
//   - dash: moves the caster forward at `dashSpeed` for `dashTime` (the dodge roll), with
//     `iframes` seconds of invulnerability;
//   - area: hits every hostile hurtbox within `areaRadius` of a point `areaOffset` ahead;
//   - dodge: evade hits during the active phase without moving;
//   - parry: during the active phase, deflect hits and stagger their source;
//   - status: applies `selfStatus` to the caster.
// While an ability runs the caster's Attacker carries its power, element and on-hit status.
//
// Projectiles move in 3D under their own simple integration (not Box2D): gravity pulls z down,
// a terrain face in the way stops them (or bounces them), falling onto a tile top lands them
// there, and a hostile hurtbox whose body (radius, [z, z + height)) they touch takes a Hit.
// Piercing projectiles go on through `pierce` targets. A projectile with an `areaRadius`
// explodes where it lands or hits. They cast blob shadows.

#include "rpg/combat/hitboxes.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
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

namespace obskur::anim {
struct AnimationEvent;
}

namespace obskur::rpg {
class StatSheet;

class StatBlock;

struct AbilityDef {
    std::string id;
    std::string name; // a string key
    std::string icon;
    std::string cost;       // resource stats and amounts: "mp 10, stamina 5"
    double cooldown = 0.5;  // seconds, from the start
    std::string clip;       // the caster's animation clip, if any
    double startup = 0.1;   // seconds, when the clip does not time the phases
    double active = 0.1;
    double recovery = 0.2;
    std::string effects;    // hitbox, projectile, dash, area, status
    double power = 100.0;
    std::string element = "physical";
    std::string onHit;      // a status applied to the targets hit
    std::string selfStatus; // the status effect's status
    std::string projectile; // a Projectile record
    double range = 64.0;    // an arcing projectile lands this far ahead
    double dashSpeed = 160.0;
    double dashTime = 0.2;
    double iframes = 0.0;
    double areaRadius = 24.0;
    double areaOffset = 0.0;
    std::string combo; // allowed follow-ups during recovery, space or comma separated
    std::string inputAim = "facing"; // facing, cursor, pose, move or evade
    std::string cancelInto; // allowed replacements during any phase
    double parryStagger = 0.25; // seconds, zero blocks without interrupting the source
};
OBSKUR_RECORD(AbilityDef, id, name, icon, cost, cooldown, clip, startup, active, recovery, effects,
              power, element, onHit, selfStatus, projectile, range, dashSpeed, dashTime, iframes,
              areaRadius, areaOffset, combo, parryStagger, inputAim, cancelInto)

struct ProjectileDef {
    std::string id;
    std::string prefab;     // its look, spawned through the system's prefab hook
    double speed = 160.0;   // units per second across the ground
    double gravity = 0.0;   // units per second², pulling z down
    bool arc = false;       // aim the launch so it lands on its target point
    double height = 8.0;    // launched this far above the caster's foot
    double lifetime = 2.0;  // seconds
    double radius = 3.0;    // its size against hurtboxes and walls
    int pierce = 0;         // targets it passes through
    int bounce = 0;         // walls it bounces off
    double power = 100.0;
    std::string element = "physical";
    std::string onHit;
    double areaRadius = 0.0; // explodes with this radius when it lands or hits
    bool shadow = true;
};
OBSKUR_RECORD(ProjectileDef, id, prefab, speed, gravity, arc, height, lifetime, radius, pierce,
              bounce, power, element, onHit, areaRadius, shadow)

// Folders "abilities" and "projectiles".
void registerAbilityRecords(data::Records& records);

// Parses "mp 10, stamina 5" (commas or spaces) into stat and amount pairs.
bool parseCost(std::string_view text, std::vector<std::pair<std::string, double>>& out,
               std::string* error = nullptr);

class AbilityLibrary {
public:
    struct Ability {
        AbilityDef def;
        std::vector<std::pair<std::string, double>> cost;
        std::vector<std::string> branches;
        std::vector<std::string> replacements;
        bool dodge = false, parry = false;
        bool hitbox = false, projectile = false, dash = false, area = false, status = false;
    };
    // With a sheet, every cost must name one of its resource stats ("mp 5" needs a resource
    // `mp`); without one, costs are only parsed.
    static std::optional<AbilityLibrary> build(std::span<const AbilityDef> abilities,
                                               std::span<const ProjectileDef> projectiles,
                                               std::vector<std::string>* errors = nullptr,
                                               const StatSheet* sheet = nullptr);
    static std::optional<AbilityLibrary> fromRecords(const data::Records& records,
                                                     std::vector<std::string>* errors = nullptr,
                                                     const StatSheet* sheet = nullptr);

    const Ability* find(std::string_view id) const;
    const ProjectileDef* projectile(std::string_view id) const;

private:
    std::map<std::string, Ability, std::less<>> abilities_;
    std::map<std::string, ProjectileDef, std::less<>> projectiles_;
};

enum class AbilityPhase : std::uint8_t { Idle, Startup, Active, Recovery };

// Component: the abilities an actor knows and their cooldowns. `known` lists ability ids;
// `bindings` binds input actions to them for the player ("attack slash, dodge roll").
struct Abilities {
    std::string known;
    std::string bindings;
    // Runtime.
    std::map<std::string, float, std::less<>> cooldowns; // seconds left
    std::string current;
    AbilityPhase phase = AbilityPhase::Idle;
    float phaseLeft = 0.0f;
    bool eventDriven = false; // the clip's frame events move the phases
    bool clipSwing = false;   // the clip's frame events open and close the swing
    std::optional<glm::vec3> aim; // the point the running ability aims at, if given
    std::optional<glm::vec2> dashDirection; // travel can differ from facing
    float basePower = 100.0f;     // the Attacker's own, restored when the ability ends
    std::string baseElement;
    std::string baseStatus;
    std::string ownedClip; // only stop playback started by this action
};
OBSKUR_COMPONENT(Abilities, known, bindings)

enum class UseResult : std::uint8_t {
    Used,
    Unknown,  // no such ability, or the actor does not know it
    Cooldown, // still cooling down
    Cost,     // not enough of a resource
    Busy,     // another ability is running
    Unable,   // staggered, stunned or dead
};

// Component: a projectile in flight.
struct Projectile {
    std::string def;
    entt::entity owner = entt::null;
    glm::vec3 velocity{0.0f};
    float age = 0.0f;
    int pierceLeft = 0;
    int bounceLeft = 0;
    std::vector<entt::entity> hit; // targets already hit
};

// Events.
struct AbilityUsed {
    entt::entity entity = entt::null;
    std::string ability;
};
struct ProjectileLanded {
    entt::entity projectile = entt::null;
    std::string def;
    glm::vec3 position{0.0f};
    bool wall = false; // stopped by a terrain face or a prop rather than landing on a top
    entt::entity prop = entt::null; // the body without a hurtbox that stopped it, if one did
};

void registerAbilityTypes(); // Abilities

class AbilitySystem {
public:
    AbilitySystem(scene::Scene& scene, std::shared_ptr<const AbilityLibrary> library,
                  std::shared_ptr<const FactionTable> factions);
    ~AbilitySystem();
    AbilitySystem(const AbilitySystem&) = delete;
    AbilitySystem& operator=(const AbilitySystem&) = delete;

    const AbilityLibrary& library() const { return *library_; }

    // Starts the ability now (checks, cost and cooldown) and runs its effects when its active
    // phase starts.
    // `aim` is a world point to face (an arcing projectile lands there); without one the
    // actor's facing is used.
    UseResult use(entt::entity actor, std::string_view ability,
                  std::optional<glm::vec3> aim = std::nullopt);

    // Interrupt once. Already committed costs, cooldowns and launched effects stand.
    bool cancel(entt::entity actor);

    // Launches a projectile from `from` toward `to` (an arcing one lands there).
    entt::entity launch(entt::entity owner, std::string_view projectile, glm::vec3 from,
                        glm::vec3 to);

    // Gives a projectile its look: the engine spawns the prefab at the position.
    std::function<entt::entity(std::string_view prefab, glm::vec3 position)> spawnPrefab;

private:
    UseResult start(entt::entity actor, std::string_view id, std::optional<glm::vec3> aim,
                    std::optional<glm::vec2> dashDirection);
    void onAnimationEvent(const anim::AnimationEvent& event);
    void update(scene::SystemContext& ctx);
    void stepProjectiles(scene::SystemContext& ctx);
    void enterPhase(entt::entity e, Abilities& a, AbilityPhase phase);
    void runEffects(entt::entity e, const AbilityLibrary::Ability& ability);
    void areaHit(entt::entity owner, glm::vec3 centre, float radius, float power,
                 const std::string& element, const std::string& status);
    bool hostile(entt::entity a, entt::entity b) const;

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    std::shared_ptr<const AbilityLibrary> library_;
    std::shared_ptr<const FactionTable> factions_;
    std::vector<anim::AnimationEvent> events_;
};

} // namespace obskur::rpg
