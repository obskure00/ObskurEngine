#pragma once

// Steering (ARCHITECTURE.md §15.7, roadmap M13.2): agents follow paths through their Box2D
// velocities, keep apart from each other, and step aside for agents in their way; followers walk
// the leader's breadcrumb trail.
//
// NavMover drives an entity's Body: each step it heads for the next waypoint of its path at its
// speed, moving on when within arriveRadius (in xy); a waypoint higher than a step above the
// feet makes it jump (an authored jump link). Separation pushes it away from other movers within
// separationRadius; avoidance turns it aside from a body standing in its way within lookAhead.
// When the last waypoint is reached `arrived` turns true and the body stops.
// A mover with a flow field and no path follows the field instead.
//
// Follower drops a breadcrumb wherever its leader has moved crumbSpacing since the last one, and
// walks the crumbs in order (so it takes the leader's way round corners and up ramps) until it is
// within spacing of the leader. A leader that moves further than teleportDistance in one step
// (a warp) clears the trail.

#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <glm/vec3.hpp>

#include <deque>
#include <memory>
#include <vector>

namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::rpg {

class FlowField;

struct NavMover {
    float speed = 60.0f;            // world units per second
    float arriveRadius = 3.0f;      // waypoint reached within this xy distance
    float separationRadius = 12.0f; // other movers closer than this push it away
    float separationWeight = 0.8f;
    float lookAhead = 20.0f; // avoidance range
    float jumpSpeed = 160.0f;

    // Runtime state (not saved in prefabs).
    std::vector<glm::vec3> path;
    std::size_t next = 0;
    bool arrived = true;
    std::shared_ptr<const FlowField> flow; // used while there is no path
};
OBSKUR_COMPONENT(NavMover, speed, arriveRadius, separationRadius, separationWeight, lookAhead,
                 jumpSpeed)

// Gives the mover a new path (the first waypoint, where it stands, is skipped when it is within
// arriveRadius).
void setPath(NavMover& mover, std::vector<glm::vec3> points);
void clearPath(NavMover& mover);

struct Follower {
    entt::entity leader = entt::null;
    float spacing = 20.0f;      // stops this close to the leader
    float crumbSpacing = 8.0f;  // the leader's trail is sampled this often
    float teleportDistance = 64.0f;
    int maxCrumbs = 128;

    // Runtime state.
    std::deque<glm::vec3> crumbs;
    glm::vec3 lastLeader{0.0f};
    bool hasLast = false;
    bool paused = false; // set by a brain that is fighting; the trail starts afresh after
};
OBSKUR_COMPONENT(Follower, leader, spacing, crumbSpacing, teleportDistance, maxCrumbs)

// Registers NavMover and Follower for prefabs, the inspector and scripts.
void registerSteeringTypes();

// The systems (Gameplay phase, in this order): followers update their movers' paths, then movers
// write their bodies' velocities. addSteering adds both as "followers" and "steering".
void followerSystem(scene::SystemContext& ctx);
void steeringSystem(scene::SystemContext& ctx);
void addSteering(scene::Scene& scene);

} // namespace obskur::rpg
