#pragma once

// The party (ARCHITECTURE.md §15.12, roadmap M13.6): a roster of PartyMember actors with one
// controlled leader.
//
//   - The leader has the PlayerController (its tuning carried over from the previous leader)
//     and the camera; it has no Follower and no Brain.
//   - Every other member follows the leader (a Follower with a NavMover) and fights with its
//     ally brain (PartyMember::brain, a Brain record whose calm state is normally "follow"):
//     on a target the brain chases and attacks, leashed to the leader, and walks back to it
//     afterwards (brain.hpp).
//   - setLeader / cycle swap control and the camera target; join and leave change the roster
//     (Lua and Ink drive them in M14). Members keep their order of joining.
//
// Members are ordinary entities that the engine keeps across map changes (they are not map
// objects; a member that came from a map is removed from it for good when it joins, through
// the engine). The roster is not saved yet (saves come with M14).

#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>

#include <string>
#include <vector>

namespace obskur::scene {
class Scene;
} // namespace obskur::scene

namespace obskur::rpg {

// Component.
struct PartyMember {
    std::string name;            // a string key, for the HUD and menus
    std::string brain = "ally";  // the Brain record used while following ("": just follow)
    float spacing = 20.0f;       // the Follower's distance behind the leader
    std::string key{}; // stable save identity, independent of the display name
};
OBSKUR_COMPONENT(PartyMember, name, brain, spacing, key)

// Events.
struct LeaderChanged {
    entt::entity from = entt::null;
    entt::entity to = entt::null;
};
struct PartyChanged {
    entt::entity member = entt::null;
    bool joined = true; // false: left
};

void registerPartyTypes(); // PartyMember

class Party {
public:
    explicit Party(scene::Scene& scene) : scene_(scene) {}

    // Adds e (giving it a PartyMember if it has none). The first member leads; later ones
    // follow. False when it is already a member or not a valid entity.
    bool join(entt::entity e);
    // Removes e: it keeps its body but loses the party's controller, follower and brain. When
    // the leader leaves, the next member leads.
    bool leave(entt::entity e);

    const std::vector<entt::entity>& members() const { return members_; }
    bool contains(entt::entity e) const;
    entt::entity leader() const { return leader_; }
    // Gives e control and the camera. False when e is not a member.
    bool setLeader(entt::entity e);
    // The next (or previous, dir < 0) member leads; returns the new leader.
    entt::entity cycle(int dir = 1);

    // Applies the roles again (after members were changed by hand, or a map load).
    void refresh();

private:
    void applyRoles(entt::entity previous);

    scene::Scene& scene_;
    std::vector<entt::entity> members_;
    entt::entity leader_ = entt::null;
};

} // namespace obskur::rpg
