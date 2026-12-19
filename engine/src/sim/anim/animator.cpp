#include "sim/anim/animator.hpp"

#include "sim/anim/graph.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>

namespace obskur::anim {

void Animator::play(std::string_view clipName, Direction dir) {
    if (clipName != clip) {
        clip = std::string(clipName);
        clipIndex = -1; // a new clip: resolved (and restarted) at the next step
    }
    direction = dir;
}

Direction directionOf(scene::Facing facing) {
    switch (facing) {
    case scene::Facing::South:
        return Direction::S;
    case scene::Facing::West:
        return Direction::W;
    case scene::Facing::East:
        return Direction::E;
    case scene::Facing::North:
        return Direction::N;
    }
    return Direction::S;
}

namespace detail {

bool resolve(Animator& a, const SpriteSheet& sheet) {
    ClipRef ref = sheet.findClip(a.clip, a.direction);
    if (ref.clip < 0) ref = {sheet.findClip(a.clip), false};
    if (ref.clip < 0 || sheet.clips[static_cast<std::size_t>(ref.clip)].sequence.empty()) {
        a.clipIndex = -1;
        return false;
    }
    const auto& next = sheet.clips[static_cast<std::size_t>(ref.clip)];
    const bool known =
        a.clipIndex >= 0 && static_cast<std::size_t>(a.clipIndex) < sheet.clips.size();
    const auto* previous = known ? &sheet.clips[static_cast<std::size_t>(a.clipIndex)] : nullptr;
    a.clipIndex = ref.clip;
    a.flip = ref.flip;
    // A live edit can shorten every direction without changing any clip indices.
    // Keep compatible turns in step. If the current pose was removed, hold the
    // nearest surviving pose for its full duration without replaying entry events.
    if (previous && previous->base == next.base &&
        previous->sequence.size() == next.sequence.size()) {
        const int position = std::clamp(a.position, 0, static_cast<int>(next.sequence.size()) - 1);
        if (position != a.position) {
            a.position = position;
            a.elapsedUs = 0;
        }
        return false;
    }
    a.position = 0;
    a.elapsedUs = 0;
    a.cycles = 0;
    a.finished = false;
    return true;
}

} // namespace detail

int currentFrame(const Animator& a, const SpriteSheet& sheet) {
    if (a.clipIndex < 0 || static_cast<std::size_t>(a.clipIndex) >= sheet.clips.size()) return -1;
    const Clip& clip = sheet.clips[static_cast<std::size_t>(a.clipIndex)];
    if (a.position < 0 || static_cast<std::size_t>(a.position) >= clip.sequence.size()) return -1;
    const int frame = clip.sequence[static_cast<std::size_t>(a.position)];
    if (frame < 0 || static_cast<std::size_t>(frame) >= sheet.frames.size()) return -1;
    return frame;
}

void animate(scene::SystemContext& ctx) {
    const assets::AssetManager* assets = ctx.scene.assets();
    if (assets == nullptr) return;
    auto view = ctx.registry.view<Animator, scene::Sprite>();
    for (const auto [e, a, sprite] : view.each()) {
        if (assets->state(a.sheet) != assets::AssetState::Ready) continue;
        const SpriteSheet& sheet = assets->get<SpriteSheet>(a.sheet);
        // A local time scale (M12.7): hitstop holds the frame.
        float dt = ctx.dt;
        if (const auto* ts = ctx.registry.try_get<scene::TimeScale>(e)) dt *= ts->scale;
        const auto emit = [&](const FrameEvent& ev, int clip) {
            ctx.events.enqueue(AnimationEvent{e, ev.name, clip, ev.frame});
        };
        int frameIndex = -1;
        if (auto* graph = ctx.registry.try_get<GraphPlayer>(e)) {
            frameIndex = graph->step(a, sheet, dt, emit);
        } else if (auto* saddle = ctx.registry.try_get<Saddle>(e)) {
            if (!prepareSaddle(ctx, e, *saddle, a, sheet)) continue;
            frameIndex = advance(a, sheet, dt, emit);
        } else if (const auto* control = ctx.registry.try_get<scene::PlayerControl>(e);
                   control && !control->moving && !control->strideClip.empty() &&
                   control->strideClip == a.clip) {
            // Hold the neutral pose without firing footsteps or pausing a later action.
            detail::resolve(a, sheet);
            a.position = 0;
            a.elapsedUs = 0;
            a.cycles = 0;
            a.finished = false;
            frameIndex = currentFrame(a, sheet);
        } else {
            frameIndex = advance(a, sheet, dt, emit);
        }
        if (frameIndex < 0) continue;
        const Frame& frame = sheet.frames[static_cast<std::size_t>(frameIndex)];
        sprite.image = a.sheet;
        sprite.srcPos = frame.pos;
        sprite.srcSize = frame.size;
        sprite.pivot = frame.pivot;
        if (a.flip) sprite.pivot.x = frame.size.x - 1 - frame.pivot.x;
        sprite.flip = static_cast<std::uint8_t>((sprite.flip & ~1u) | (a.flip ? 1u : 0u));
    }
}

void registerAnimComponents() {
    scene::registerComponent<Animator>();
    scene::registerComponent<Saddle>();
    scene::markAssetField<Saddle>("rider");
    scene::markAssetField<Animator>("sheet");
    scene::registerEnum<Direction>("Direction", {{"E", Direction::E},
                                                 {"NE", Direction::NE},
                                                 {"N", Direction::N},
                                                 {"NW", Direction::NW},
                                                 {"W", Direction::W},
                                                 {"SW", Direction::SW},
                                                 {"S", Direction::S},
                                                 {"SE", Direction::SE}});
}

} // namespace obskur::anim
