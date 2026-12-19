#pragma once

// The RPG player controller and interaction (ARCHITECTURE.md §15.5, §15.12; roadmap M12.3).
//
// PlayerController moves its entity's Body from the "move" axis (screen space, §4.1), jumps on
// "jump" with a buffer (a press shortly before landing still jumps) and coyote time (a press
// shortly after walking off a ledge still jumps), and picks the interactable it would use:
//
//   - within the Interactable's range (horizontal distance between the two positions),
//   - at a compatible height: the target's span [z, z + its Body height] within
//     heightTolerance of the actor's [z, z + height], so a lever on the cliff above is out
//     of reach while a sign on the same floor is not,
//   - in front, when the Interactable says facingRequired (within 60° of the facing),
//   - the nearest, weighted towards straight ahead; ties go to the lower entity.
//
// The pick is the controller's `focus`, which the HUD prompt shows; "interact" sends
// Interacted{actor, target, kind}, which scripts receive as on_interact(self, actor).
// A Statuses flag `stunned` stops everything; `rooted` stops moving and jumping.

#include "sim/scene/player_control.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <string>

namespace obskur::world {
class TileMap;
}
namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::rpg {

struct PlayerController {
    float speed = 90.0f;      // world units per second
    float jumpSpeed = 160.0f; // take-off speed (160 clears a 16-unit ledge)
    float jumpBuffer = 0.12f; // seconds a jump press waits for the ground
    float coyoteTime = 0.1f;  // seconds after leaving the ground that a jump still works
    scene::Facing facing = scene::Facing::South; // written by the system
    bool moving = false;                         // written by the system

    // Runtime state (not saved in prefabs).
    float bufferLeft = 0.0f;
    float coyoteLeft = 0.0f;
    entt::entity focus = entt::null; // the interactable "interact" would use
};
OBSKUR_COMPONENT(PlayerController, speed, jumpSpeed, jumpBuffer, coyoteTime, facing, moving)

struct Interactable {
    std::string kind = "use";             // "door", "sign", "lever", ... for scripts and quests
    std::string prompt = "@interact.use"; // the HUD prompt, a string key or text
    float range = 16.0f;
    float heightTolerance = 8.0f;
    bool facingRequired = true;
    bool enabled = true;
};
OBSKUR_COMPONENT(Interactable, kind, prompt, range, heightTolerance, facingRequired, enabled)

// Stock props (engine assets prefabs/Door.json, Sign.json, Lever.json, with scripts in
// scripts/stock/). Tiled objects set their fields as properties ("Door.spawn").
struct Door {
    std::string map;   // empty: a spawn in this map
    std::string spawn; // where the actor arrives
};
OBSKUR_COMPONENT(Door, map, spawn)

struct Sign {
    std::string text; // a string key (written with its leading at sign) or plain text
};
OBSKUR_COMPONENT(Sign, text)

struct Lever {
    bool on = false;
    std::string flag; // a world flag that follows the lever (and sets it on a reload)
};
OBSKUR_COMPONENT(Lever, on, flag)

// Event: an actor used an interactable.
struct Interacted {
    entt::entity actor = entt::null;
    entt::entity target = entt::null;
    std::string kind;
};

// Registers PlayerController, Interactable and the stock props for prefabs, the inspector and
// scripts.
void registerActorTypes();

// The world direction (unit length) a facing looks along.
glm::vec2 facingDirection(scene::Facing facing);

struct InteractQuery {
    glm::vec3 position{0.0f};   // the actor's feet
    float height = 16.0f;       // the actor's height
    glm::vec2 facing{0.0f, 1.0f}; // world direction, unit length
    entt::entity self = entt::null;
    const world::TileMap* map = nullptr;
};

// The interactable the actor would use, or entt::null (see the rules above).
entt::entity pickInteractable(const entt::registry& registry, const InteractQuery& query);

// The system (Gameplay phase). addPlayerController adds it as "player controller".
void playerController(scene::SystemContext& ctx);
void addPlayerController(scene::Scene& scene);

} // namespace obskur::rpg
