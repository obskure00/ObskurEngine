#pragma once

// Factions, hitboxes and hurtboxes (ARCHITECTURE.md §15.6, §7.3; roadmap M12.6).
//
// Factions are records (folder `factions/`): { "player": { "allies": "villagers" },
// "bandits": { "neutral": "wildlife" } }. Two entities are friendly when they share a faction
// or either lists the other in `allies`, neutral when either lists the other in `neutral`, and
// hostile otherwise. Hits land only on hostile targets unless the swing allows friendly fire.
//
// Hitboxes are the `hit:*` slices of the frame an entity's Animator shows, live while its
// Attacker has a swing open: the animation's `hitbox:on` and `hitbox:off` frame events open and
// close one, or code calls beginSwing/endSwing. A slice becomes a box in the world: across the
// screen it spans the slice's columns around the foot point (one pixel is half a world unit
// along x and −y), in depth it spans Attacker::depth, and in height it spans the slice's rows
// above the foot (one pixel per unit). Hurtboxes are the targets' bodies: the box is tested with
// a Box2D overlap query that keeps bodies whose extent [z, z + height) meets the slice's span,
// so a slash cannot reach a target on the ledge above.
//
// Each swing hits a target once (the swing keeps the targets it hit); a new swing starts a new
// list. Hits are sent as Hit events in the Combat phase.

#include "sim/anim/animator.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {
class Scene;
}

namespace obskur::rpg {

struct FactionDef {
    std::string id;
    std::string name;
    std::string allies;  // faction ids, commas or spaces
    std::string neutral; // faction ids
};
OBSKUR_RECORD(FactionDef, id, name, allies, neutral)

void registerFactionRecords(data::Records& records);

enum class Relation : std::uint8_t { Friendly, Neutral, Hostile };

class FactionTable {
public:
    // Errors are "id: why" (an ally or neutral that is not a faction).
    static std::optional<FactionTable> build(std::span<const FactionDef> defs,
                                             std::vector<std::string>* errors = nullptr);
    static std::optional<FactionTable> fromRecords(const data::Records& records,
                                                   std::vector<std::string>* errors = nullptr);
    // Unknown or empty factions are hostile to everyone but themselves.
    Relation relation(std::string_view a, std::string_view b) const;

private:
    std::map<std::string, FactionDef, std::less<>> defs_;
    std::map<std::pair<std::string, std::string>, Relation> pairs_;
};

// Component: the faction an entity belongs to.
struct Faction {
    std::string id;
};
OBSKUR_COMPONENT(Faction, id)

// Component: can be hit (its Body is the hurtbox). Disabled while invulnerable.
struct Hurtbox {
    bool enabled = true;
    float iframes = 0.0f; // seconds of invulnerability after taking a hit (M12.7)
};
OBSKUR_COMPONENT(Hurtbox, enabled, iframes)

// Component: deals hits from its frame's hit:* slices while a swing is open.
struct Attacker {
    float depth = 12.0f;       // the boxes' extent in depth, world units
    bool friendlyFire = false; // the swing may hit friendly and neutral targets
    float power = 100.0f;      // the swing's power for the damage formula (M12.7)
    std::string element = "physical";
    // Runtime state.
    bool swinging = false;
    std::uint32_t swing = 0; // counts swings; Hit carries it
    std::vector<entt::entity> hit; // hit in this swing
    std::string status;            // applied to targets hit (an ability's onHit, M12.8)
};
OBSKUR_COMPONENT(Attacker, depth, friendlyFire, power, element)

// Event: a hitbox met a hostile hurtbox (once per swing and target).
struct Hit {
    entt::entity attacker = entt::null;
    entt::entity target = entt::null;
    std::uint32_t swing = 0;
    std::string hitbox; // the slice: "hit:blade"
    glm::vec3 point{0.0f}; // the box's centre at the target's height span
    float power = -1.0f;   // negative: the attacker's Attacker::power (M12.7)
    std::string element;   // empty: the attacker's Attacker::element
    std::string status;    // a status effect applied to the target (M12.8)
};

void beginSwing(Attacker& attacker);
void endSwing(Attacker& attacker);

struct WorldHitbox {
    std::string name;
    std::array<glm::vec2, 4> corners{};
    float zMin = 0.0f;
    float zMax = 0.0f;
    glm::vec3 centre{0.0f};
};

// The world boxes of a frame's hit:* slices for a sprite whose foot is at `foot` (flip mirrors
// the frame, as a west clip drawn from an east one).
std::vector<WorldHitbox> hitboxesOf(const anim::Frame& frame, bool flip, glm::vec3 foot,
                                    float depth);

void registerCombatTypes(); // Faction, Hurtbox and Attacker

// The "hitboxes" system (Combat phase) over entities with an Attacker, an Animator and a
// Transform; the scene needs assets() for the sheets. Frame events open and close swings.
class HitboxSystem {
public:
    HitboxSystem(scene::Scene& scene, std::shared_ptr<const FactionTable> factions);
    ~HitboxSystem();
    HitboxSystem(const HitboxSystem&) = delete;
    HitboxSystem& operator=(const HitboxSystem&) = delete;

private:
    void onAnimationEvent(const anim::AnimationEvent& event);

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    std::shared_ptr<const FactionTable> factions_;
};

} // namespace obskur::rpg
