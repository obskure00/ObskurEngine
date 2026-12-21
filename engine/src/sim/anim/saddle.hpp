#pragma once

#include "sim/anim/animator.hpp"

#include <glm/vec3.hpp>

namespace obskur::scene {
struct Prefab;
}

namespace obskur::anim {

// An animation pair with one foot, facing and clock. The Animator owns the
// mount sheet. The rider's sheet follows its frame via the "saddle" layer.
// Portable saves resume the last committed pose, even midway through a clip.
struct Saddle {
    assets::AssetId rider = assets::kNoAsset;
    bool mounted = true;
    std::string action;
    bool transitioning = false;
    bool blocked = false;
    bool toggle = false; // native one-shot request, ignored while transitioning
    glm::vec3 release{}; // checked world position at the end of dismount
};
OBSKUR_COMPONENT(Saddle, rider, mounted, action)

// Optional gameplay on a player with a Saddle. The owner carries the horse's
// identity, assets and parking position even while travelling on foot.
struct PersonalMount {
    std::string id;
    assets::AssetId foot = assets::kNoAsset;
    std::string summon = "quick2";
    assets::AssetId horse = assets::kNoAsset;
    std::string parkedMap;
    float x = 0, y = 0, z = 0;
    Direction facing = Direction::S;
    float rideSpeed = 90.f;
    float rideHeight = 26.f;

    bool parked() const { return !parkedMap.empty(); }
};
OBSKUR_COMPONENT(PersonalMount, id, foot, summon, horse, parkedMap, x, y, z, facing, rideSpeed,
                 rideHeight)

// Empty for a valid prefab or a project without the component.
std::string mountProblem(const scene::Prefab& prefab);
bool validSaddle(const SpriteSheet& horse, const SpriteSheet& rider, Direction facing);
bool onFoot(const entt::registry& registry, entt::entity actor);

// Before advancing the Animator. Exclusive with GraphPlayer on the same actor.
bool prepareSaddle(scene::SystemContext& ctx, entt::entity actor, Saddle& saddle,
                   Animator& animator, const SpriteSheet& mount);

} // namespace obskur::anim
