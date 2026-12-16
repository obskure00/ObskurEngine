#include "rpg/ai/steering.hpp"

#include "rpg/ai/pathfinding.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/status.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include <algorithm>
#include <cmath>

namespace obskur::rpg {

namespace {

float xyDistance(glm::vec3 a, glm::vec3 b) {
    return glm::length(glm::vec2(a) - glm::vec2(b));
}

glm::vec2 unit(glm::vec2 v) {
    const float len = glm::length(v);
    return len > 1.0e-5f ? v / len : glm::vec2{0.0f, 0.0f};
}

} // namespace

void registerSteeringTypes() {
    scene::registerComponent<NavMover>();
    scene::registerComponent<Follower>();
}

void setPath(NavMover& mover, std::vector<glm::vec3> points) {
    mover.path = std::move(points);
    mover.next = 0;
    mover.arrived = mover.path.empty();
}

void clearPath(NavMover& mover) {
    mover.path.clear();
    mover.next = 0;
    mover.arrived = true;
}

void followerSystem(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    auto view = reg.view<Follower, NavMover, scene::Transform>();
    for (const auto [e, f, mover, t] : view.each()) {
        if (f.paused) { // the brain moves it
            f.crumbs.clear();
            f.hasLast = false;
            continue;
        }
        if (f.leader == entt::null || !reg.valid(f.leader)) {
            f.crumbs.clear();
            f.hasLast = false;
            clearPath(mover);
            continue;
        }
        const auto* lt = reg.try_get<scene::Transform>(f.leader);
        if (lt == nullptr) continue;
        const glm::vec3 leader{lt->x, lt->y, lt->z};
        const glm::vec3 self{t.x, t.y, t.z};
        // The trail.
        if (f.hasLast && glm::length(leader - f.lastLeader) > f.teleportDistance) f.crumbs.clear();
        if (f.crumbs.empty() || glm::length(leader - f.crumbs.back()) >= f.crumbSpacing) {
            f.crumbs.push_back(leader);
            while (f.crumbs.size() > static_cast<std::size_t>(std::max(f.maxCrumbs, 1)))
                f.crumbs.pop_front();
        }
        f.lastLeader = leader;
        f.hasLast = true;
        // Crumbs already reached.
        while (!f.crumbs.empty() && xyDistance(self, f.crumbs.front()) < mover.arriveRadius) {
            f.crumbs.pop_front();
        }
        // Close enough: wait.
        if (xyDistance(self, leader) <= f.spacing &&
            std::fabs(self.z - leader.z) <= f.crumbSpacing) {
            clearPath(mover);
            continue;
        }
        setPath(mover, std::vector<glm::vec3>(f.crumbs.begin(), f.crumbs.end()));
    }
}

void steeringSystem(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    struct Other {
        entt::entity e;
        glm::vec3 pos;
        float radius;
        float height;
        bool mover;
    };
    std::vector<Other> others;
    for (const auto [e, b, t] : reg.view<physics::Body, scene::Transform>().each()) {
        others.push_back({e, {t.x, t.y, t.z}, b.radius, b.height, reg.all_of<NavMover>(e)});
    }

    auto view = reg.view<NavMover, physics::Body, scene::Transform>();
    for (const auto [e, m, body, t] : view.each()) {
        bool stopped = reg.any_of<Stagger, Dead>(e);
        if (const auto* st = reg.try_get<Statuses>(e)) {
            stopped = stopped || st->effects.hasFlag("stunned") || st->effects.hasFlag("rooted");
        }
        if (reg.any_of<Knockback, Hitstop>(e)) continue; // they own the velocity
        if (stopped) {
            body.velocity = {0.0f, 0.0f};
            continue;
        }
        const glm::vec3 pos{t.x, t.y, t.z};

        // Where to go.
        glm::vec2 dir{0.0f, 0.0f};
        if (!m.path.empty()) {
            while (m.next < m.path.size() && xyDistance(pos, m.path[m.next]) < m.arriveRadius) {
                ++m.next;
            }
            if (m.next >= m.path.size()) {
                m.arrived = true;
            } else {
                m.arrived = false;
                const glm::vec3 target = m.path[m.next];
                dir = unit(glm::vec2(target) - glm::vec2(pos));
                // An authored jump: the next waypoint stands higher than a step.
                if (body.onGround && target.z > pos.z + body.stepUp + 0.5f &&
                    xyDistance(pos, target) < 24.0f) {
                    body.vz = m.jumpSpeed;
                    body.onGround = false;
                }
            }
        } else if (m.flow) {
            dir = m.flow->direction(pos);
            m.arrived = dir == glm::vec2{0.0f, 0.0f};
        } else {
            m.arrived = true;
        }

        // Separation from other movers, and avoidance of bodies ahead.
        glm::vec2 push{0.0f, 0.0f};
        for (const Other& o : others) {
            if (o.e == e) continue;
            if (o.pos.z >= pos.z + body.height || pos.z >= o.pos.z + o.height) continue;
            const glm::vec2 rel = glm::vec2(o.pos) - glm::vec2(pos);
            const float d = glm::length(rel);
            if (o.mover && d < m.separationRadius && d > 1.0e-4f) {
                push -= rel / d * (1.0f - d / m.separationRadius) * m.separationWeight;
            }
            if (dir != glm::vec2{0.0f, 0.0f}) {
                const float along = glm::dot(rel, dir);
                const glm::vec2 side{-dir.y, dir.x};
                const float lateral = glm::dot(rel, side);
                const float room = body.radius + o.radius;
                if (along > 0.0f && along < m.lookAhead && std::fabs(lateral) < room) {
                    // Turn away from the side it stands on (to the left when dead ahead).
                    const float away = lateral > 0.0f ? -1.0f : 1.0f;
                    push += side * away * (1.0f - along / m.lookAhead);
                }
            }
        }

        glm::vec2 v = (dir + push) * m.speed;
        const float len = glm::length(v);
        if (len > m.speed) v *= m.speed / len;
        body.velocity = v;
    }
}

void addSteering(scene::Scene& scene) {
    scene.systems().add(scene::Phase::Gameplay, "followers", &followerSystem);
    scene.systems().add(scene::Phase::Gameplay, "steering", &steeringSystem);
}

} // namespace obskur::rpg
