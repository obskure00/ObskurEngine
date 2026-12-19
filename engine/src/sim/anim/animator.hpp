#pragma once

// The Animator component and system (ARCHITECTURE.md §11, roadmap M4.2). An Animator plays a
// clip of a sprite sheet asset (anim::SpriteSheet) on the entity's Sprite: every fixed step it
// advances the clip by dt, and writes the current frame's rectangle, pivot and flip into the
// Sprite. Frame events are emitted as AnimationEvent on the scene's dispatcher (§7.4), delivered
// at the end of the animation phase.

#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scheduler.hpp"

#include <entt/entity/entity.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace obskur::scene {
enum class Facing : std::uint8_t;
}

namespace obskur::anim {

struct Animator {
    // The sprite sheet asset by id; the component holds no reference, so whoever spawns the
    // entity keeps the handle (or its load group). Sprite::image is set to it.
    assets::AssetId sheet = assets::kNoAsset;
    // The clip: a directional set's base name ("walk", played in `direction`) or a full tag name.
    std::string clip;
    Direction direction = Direction::S;
    float speed = 1.0f; // playback rate
    bool playing = true;

    // Playback state, written by the system.
    int clipIndex = -1; // in the sheet's clips; -1 until resolved
    bool flip = false; // drawing the clip mirrored (a direction filled by a mirror rule)
    int position = 0; // index into the clip's sequence
    std::int64_t elapsedUs = 0; // time spent on the current frame
    int cycles = 0; // completed cycles
    bool finished =
        false; // a clip with a repeat count has played them all and holds its last frame

    // Plays `clip` facing `dir`. Restarts only when the clip changes; turning within a set keeps
    // the frame and time, so a walk cycle stays in step.
    void play(std::string_view clipName, Direction dir);
    void play(std::string_view clipName) { play(clipName, direction); }
};
OBSKUR_COMPONENT(Animator, sheet, clip, direction, speed, playing)

// Sent for every frame event (§11) when its frame starts: on the clip's first frame when it
// starts, and each time play reaches the frame.
struct AnimationEvent {
    entt::entity entity = entt::null;
    std::string name; // "footstep", "hitbox:on"
    int clip = -1; // in the sheet's clips
    int frame = 0; // counted from the tag's first frame
};

// The directional-set direction for a four-way facing (scene::playerControl).
Direction directionOf(scene::Facing facing);

// Advances an animator by dt seconds against its sheet and returns the sheet frame to show (−1
// when the clip cannot be resolved). Events of every frame entered go to `onEvent`. Exposed for
// tests; the system calls it.
template <class OnEvent>
int advance(Animator& a, const SpriteSheet& sheet, float dt, OnEvent&& onEvent);

// The sheet frame an animator shows now, or −1 before its clip resolves (or when it cannot).
int currentFrame(const Animator& a, const SpriteSheet& sheet);

// The system: for each entity with Animator and Sprite whose sheet is loaded, advances the
// animator and writes Sprite::image (the sheet id), its source rectangle, pivot and flip. The
// scene runs it first in Phase::Animation; it needs Scene::assets().
void animate(scene::SystemContext& ctx);

// Registers Animator with entt::meta (Scene's constructor calls it).
void registerAnimComponents();

// --- implementation ------------------------------------------------------------------------------

namespace detail {
// Resolves the clip after a play() or a sheet reload; true when the clip changed.
bool resolve(Animator& a, const SpriteSheet& sheet);
template <class OnEvent>
int advanceResolved(Animator& a, const SpriteSheet& sheet, float dt, OnEvent&& onEvent,
                    bool restarted) {
    if (a.clipIndex < 0) return -1;
    const Clip& clip = sheet.clips[static_cast<std::size_t>(a.clipIndex)];
    const auto fire = [&](int sheetFrame) {
        for (const FrameEvent& e : clip.events) {
            if (e.frame == sheetFrame - clip.from) onEvent(e, a.clipIndex);
        }
    };
    if (restarted) fire(clip.sequence[0]);
    const auto length = static_cast<int>(clip.sequence.size());
    if (a.playing && !a.finished) {
        a.elapsedUs += static_cast<std::int64_t>(
            static_cast<double>(dt) * static_cast<double>(a.speed) * 1e6 + 0.5);
        for (;;) {
            const int sheetFrame = clip.sequence[static_cast<std::size_t>(a.position)];
            const std::int64_t duration =
                std::int64_t{1000} * sheet.frames[static_cast<std::size_t>(sheetFrame)].durationMs;
            if (a.elapsedUs < duration) break;
            a.elapsedUs -= duration;
            if (++a.position >= length) {
                ++a.cycles;
                if (clip.repeat > 0 && a.cycles >= clip.repeat) {
                    a.position = length - 1;
                    a.elapsedUs = 0;
                    a.finished = true;
                    break;
                }
                a.position = 0;
            }
            fire(clip.sequence[static_cast<std::size_t>(a.position)]);
        }
    }
    return clip.sequence[static_cast<std::size_t>(a.position)];
}

} // namespace detail

template <class OnEvent>
int advance(Animator& a, const SpriteSheet& sheet, float dt, OnEvent&& onEvent) {
    return detail::advanceResolved(a, sheet, dt, onEvent, detail::resolve(a, sheet));
}

} // namespace obskur::anim
