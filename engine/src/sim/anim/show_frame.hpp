#pragma once

#include "sim/anim/animator.hpp"
#include "sim/scene/components.hpp"

namespace obskur::anim {
// Apply the current pose without advancing its clock or emitting events.
inline void showFrame(scene::Sprite& sprite, const Animator& a, const Frame& frame) {
    sprite.image = a.sheet;
    sprite.srcPos = frame.pos;
    sprite.srcSize = frame.size;
    sprite.pivot = frame.pivot;
    if (a.flip) sprite.pivot.x = frame.size.x - 1 - frame.pivot.x;
    sprite.flip = static_cast<std::uint8_t>((sprite.flip & ~1u) | (a.flip ? 1u : 0u));
}

inline void showPose(scene::Sprite& sprite, Animator& a, const SpriteSheet& sheet) {
    detail::resolve(a, sheet);
    const auto frame = currentFrame(a, sheet);
    if (frame >= 0) showFrame(sprite, a, sheet.frames[static_cast<std::size_t>(frame)]);
}
} // namespace obskur::anim
