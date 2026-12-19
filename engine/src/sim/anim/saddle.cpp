#include "sim/anim/saddle.hpp"

#include "sim/anim/composition.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <cmath>
#include <utility>

namespace obskur::anim {
namespace {
// Verify both ways before leaving the mounted pose. A missing return
// clip must never strand a player beside the horse with movement locked.
bool canTransition(const SpriteSheet& mount, const SpriteSheet& rider, Direction facing,
                   const scene::SpriteLayer& layer) {
    for (const auto* tag : {"ride", "dismount", "beside", "mount"}) {
        const auto ref = mount.findClip(tag, facing);
        if (ref.clip < 0) return false;
        const auto& clip = mount.clips[static_cast<std::size_t>(ref.clip)];
        if (clip.sequence.empty()) return false;
        if ((clip.base == "mount" || clip.base == "dismount") && clip.repeat != 1) return false;
        for (int frame : clip.sequence) {
            const auto i = static_cast<std::size_t>(frame);
            if (i >= mount.frames.size() || i >= rider.frames.size()) return false;
            const auto pose = placeLayer(mount.frames[i], rider.frames[i], layer, facing, 0);
            if (!pose.warning.empty() || pose.socket != "attach:saddle") return false;
        }
    }
    return true;
}
// The rider's foot in the final pose, in world units relative to the horse.
// Mirroring swaps world axes. The release pose must remain on level ground.
bool roomBeside(scene::SystemContext& ctx, entt::entity actor, const SpriteSheet& horse,
                const SpriteSheet& rider, Direction facing, const scene::SpriteLayer& layer) {
    const auto* body = ctx.registry.try_get<physics::Body>(actor);
    const auto* foot = ctx.registry.try_get<scene::Transform>(actor);
    if (!body || !foot || !body->onGround) return false;
    const auto ref = horse.findClip("beside", facing);
    if (ref.clip < 0) return false;
    const auto& sequence = horse.clips[static_cast<std::size_t>(ref.clip)].sequence;
    if (sequence.empty()) return false;
    const auto i = static_cast<std::size_t>(sequence.front());
    if (i >= horse.frames.size() || i >= rider.frames.size()) return false;
    const auto& base = horse.frames[i];
    const auto& part = rider.frames[i];
    const auto pose = placeLayer(base, part, layer, facing, 0);
    if (!pose.warning.empty() || pose.socket != "attach:saddle") return false;
    const auto offset = pose.offset + part.pivot - base.pivot;
    const float halfX = float(offset.x) * (ref.flip ? -0.5f : 0.5f);
    const glm::vec2 from{foot->x, foot->y};
    const glm::vec2 to = from + glm::vec2{float(offset.y) + halfX, float(offset.y) - halfX};
    constexpr float radius = 4.f, height = 22.f;
    const float z = foot->z;
    const auto& map = ctx.scene.map();
    const auto floor = world::groundZ(map, to, z + 0.5f);
    if (!floor || std::abs(*floor - z) > 0.5f) return false;
    const auto ceiling = world::ceilingZ(map, {to, *floor}, 0.f);
    if (ceiling && *ceiling < *floor + height) return false;
    return !ctx.scene.physics().castCircle(from, to, radius, z, z + height,
                                           entt::to_integral(actor));
}
} // namespace

bool prepareSaddle(scene::SystemContext& ctx, entt::entity actor, Saddle& saddle, Animator& a,
                   const SpriteSheet& mount) {
    const auto* assets = ctx.scene.assets();
    if (!assets || assets->state(saddle.rider) != assets::AssetState::Ready) return false;
    const auto& rider = assets->get<SpriteSheet>(saddle.rider);
    auto& layers = ctx.registry.get_or_emplace<scene::SpriteLayers>(actor);
    auto* layer = layers.find("saddle");
    if (!layer || layer->image != saddle.rider) {
        layers.set({.name = "saddle", .path = {}, .image = saddle.rider});
        layer = layers.find("saddle");
    }
    const auto* control = ctx.registry.try_get<scene::PlayerControl>(actor);
    const bool moving = control && control->moving;
    const bool toggle = std::exchange(saddle.toggle, false) ||
                        (control && !saddle.action.empty() && ctx.input.pressed(saddle.action));
    const auto clear = [&] { return roomBeside(ctx, actor, mount, rider, a.direction, *layer); };
    if ((saddle.transitioning || (toggle && !moving)) &&
        !canTransition(mount, rider, a.direction, *layer)) {
        saddle.blocked = true;
        saddle.transitioning = false;
        saddle.mounted = true;
    } else if (saddle.transitioning) {
        if (a.finished) {
            saddle.blocked = saddle.mounted && !clear();
            if (!saddle.blocked) saddle.mounted = !saddle.mounted;
            saddle.transitioning = false;
        }
    } else if (toggle && !moving) {
        saddle.blocked = saddle.mounted && !clear();
        saddle.transitioning = !saddle.blocked;
    }
    if (saddle.transitioning) {
        a.play(saddle.mounted ? "dismount" : "mount");
        a.playing = true;
    } else {
        a.play(saddle.mounted ? "ride" : "beside");
        a.playing = saddle.mounted && moving;
    }
    return true;
}
} // namespace obskur::anim
