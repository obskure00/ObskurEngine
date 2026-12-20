#include "rpg/actors/controller.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/status.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/pose_direction.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <cmath>
#include <limits>

namespace obskur::rpg {

// Opt-in for projects that alternate a directional stride with ability clips.
// Other controllers can keep their own animation graph or script.
struct CombatStride {
    std::string clip = "run";
};
OBSKUR_COMPONENT(CombatStride, clip)

void registerActorTypes() {
    scene::registerComponent<CombatStride>();
    scene::registerComponent<PlayerController>();
    scene::registerComponent<Interactable>();
    scene::registerComponent<Door>();
    scene::registerComponent<Sign>();
    scene::registerComponent<Lever>();
}

glm::vec2 facingDirection(scene::Facing facing) {
    switch (facing) {
    case scene::Facing::South:
        return scene::screenToWorldDirection({0.0f, 1.0f});
    case scene::Facing::West:
        return scene::screenToWorldDirection({-1.0f, 0.0f});
    case scene::Facing::East:
        return scene::screenToWorldDirection({1.0f, 0.0f});
    case scene::Facing::North:
        return scene::screenToWorldDirection({0.0f, -1.0f});
    }
    return {0.0f, 1.0f};
}

entt::entity pickInteractable(const entt::registry& registry, const InteractQuery& query) {
    constexpr float kFrontCos = 0.5f; // 60° either side of the facing
    const bool stacked = query.map && query.map->floorCount() > 1;
    const int floor = stacked ? world::supportFloor(*query.map, query.position) : 0;
    if (floor < 0) return entt::null;
    entt::entity best = entt::null;
    float bestScore = std::numeric_limits<float>::max();
    for (const auto [e, it, t] : registry.view<Interactable, scene::Transform>().each()) {
        if (!it.enabled || e == query.self) continue;
        const glm::vec2 d{t.x - query.position.x, t.y - query.position.y};
        const float dist = std::sqrt(d.x * d.x + d.y * d.y);
        if (dist > it.range) continue;
        if (stacked && world::supportFloor(*query.map, {t.x, t.y, t.z}) != floor) continue;
        // Heights: the target's span against the actor's, with the tolerance.
        const auto* body = registry.try_get<physics::Body>(e);
        const float top = t.z + (body != nullptr ? body->height : 0.0f);
        if (t.z > query.position.z + query.height + it.heightTolerance ||
            top < query.position.z - it.heightTolerance) {
            continue;
        }
        // In front: the angle between the facing and the direction to the target. A target at
        // the actor's own position counts as straight ahead.
        const float cosine =
            dist > 1e-4f ? (d.x * query.facing.x + d.y * query.facing.y) / dist : 1.0f;
        if (it.facingRequired && cosine < kFrontCos) continue;
        const float score = dist * (2.0f - cosine) + std::abs(t.z - query.position.z) * 0.25f;
        if (score < bestScore || (score == bestScore && e < best)) {
            best = e;
            bestScore = score;
        }
    }
    return best;
}

void playerController(scene::SystemContext& ctx) {
    const glm::vec2 move = ctx.input.axis("move");
    const float amount = std::sqrt(move.x * move.x + move.y * move.y);
    const bool jumpPressed = ctx.input.pressed("jump");
    const bool interactPressed = ctx.input.pressed("interact");
    auto view = ctx.registry.view<PlayerController, physics::Body, scene::Transform>();
    for (const auto [e, c, body, t] : view.each()) {
        bool stunned = false;
        bool rooted = false;
        if (const auto* st = ctx.registry.try_get<Statuses>(e)) {
            stunned = st->effects.hasFlag("stunned");
            rooted = stunned || st->effects.hasFlag("rooted");
        }
        // Staggered or dead actors do nothing; knockback and hitstop own the velocity.
        if (ctx.registry.any_of<Stagger, Dead>(e)) {
            stunned = true;
            rooted = true;
        }
        const bool pushed = ctx.registry.any_of<Knockback, Hitstop>(e);
        // Moving.
        c.moving = !rooted && !pushed && amount > 0.0f;
        if (!pushed) {
            body.velocity =
                c.moving ? scene::screenToWorldDirection(move) * (c.speed * std::fmin(amount, 1.0f))
                         : glm::vec2{0.0f, 0.0f};
        }
        if (!stunned && amount > 0.0f) c.facing = scene::facingFrom(move);

        if (const auto* stride = ctx.registry.try_get<CombatStride>(e);
            stride && !stride->clip.empty() && !stunned && !pushed) {
            const auto* action = ctx.registry.try_get<Abilities>(e);
            auto* pose = ctx.registry.try_get<anim::Animator>(e);
            if (pose && action && !action->ownedClip.empty()) {
                // Strafe during a targeted wind-up without turning the weapon away.
                pose->direction = anim::directionOf(c.facing);
                if (action->aim) {
                    const auto delta = glm::vec2(*action->aim) - glm::vec2(t.x, t.y);
                    if (delta != glm::vec2{})
                        pose->direction = anim::poseDirection(scene::worldToScreenDirection(delta));
                }
            } else if (pose) {
                pose->play(stride->clip, anim::directionOf(c.facing));
                pose->playing = c.moving;
                if (!c.moving) {
                    pose->position = 0;
                    pose->elapsedUs = 0;
                }
            }
        }

        // Jumping: the buffer holds a press, coyote time holds the ground.
        if (body.onGround) {
            c.coyoteLeft = c.coyoteTime;
        } else {
            c.coyoteLeft = std::fmax(c.coyoteLeft - ctx.dt, 0.0f);
        }
        if (jumpPressed && !rooted) {
            c.bufferLeft = c.jumpBuffer > 0.0f ? c.jumpBuffer : ctx.dt * 0.5f;
        }
        const bool grounded = body.onGround || c.coyoteLeft > 0.0f;
        if (c.bufferLeft > 0.0f && grounded && !rooted && body.vz <= 0.0f) {
            body.vz = c.jumpSpeed;
            c.bufferLeft = 0.0f;
            c.coyoteLeft = 0.0f;
        } else {
            c.bufferLeft = std::fmax(c.bufferLeft - ctx.dt, 0.0f);
        }

        // Interaction.
        c.focus = stunned ? entt::entity{entt::null}
                          : pickInteractable(ctx.registry, InteractQuery{
                                                               .position = {t.x, t.y, t.z},
                                                               .height = body.height,
                                                               .facing = facingDirection(c.facing),
                                                               .self = e,
                                                               .map = &ctx.scene.map(),
                                                           });
        if (interactPressed && c.focus != entt::null) {
            ctx.events.enqueue(Interacted{.actor = e,
                                          .target = c.focus,
                                          .kind = ctx.registry.get<Interactable>(c.focus).kind});
        }
    }
}

void addPlayerController(scene::Scene& scene) {
    scene.systems().add(scene::Phase::Gameplay, "player controller", &playerController);
}

} // namespace obskur::rpg
