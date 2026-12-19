#pragma once

#include "sim/anim/animator.hpp"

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
};
OBSKUR_COMPONENT(Saddle, rider, mounted, action)

// Before advancing the Animator. Exclusive with GraphPlayer on the same actor.
bool prepareSaddle(scene::SystemContext& ctx, entt::entity actor, Saddle& saddle,
                   Animator& animator, const SpriteSheet& mount);

} // namespace obskur::anim
