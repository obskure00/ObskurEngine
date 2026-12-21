#include "sim/anim/saddle.hpp"

#include "sim/anim/composition.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"
#include <algorithm>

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
                const SpriteSheet& rider, Direction facing, const scene::SpriteLayer& layer,
                glm::vec3& release) {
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
    const float radius = body->radius;
    constexpr float height = 22.f;
    const float z = foot->z;
    const auto& map = ctx.scene.map();
    const auto floor = world::groundZ(map, to, z + 0.5f);
    if (!floor || std::abs(*floor - z) > 0.5f) return false;
    const auto ceiling = world::ceilingZ(map, {to, *floor}, 0.f);
    if (ceiling && *ceiling < *floor + height) return false;
    release = {to, *floor};
    return !ctx.scene.physics().blockedCircle(to, radius, *floor, *floor + height,
                                              entt::to_integral(actor)) &&
           !ctx.scene.physics().castCircle(from, to, radius, z, z + height,
                                           entt::to_integral(actor));
}
} // namespace

bool validSaddle(const SpriteSheet& horse, const SpriteSheet& rider, Direction facing) {
    return canTransition(horse, rider, facing, {.name = "saddle", .path = {}});
}

std::string mountProblem(const scene::Prefab& prefab) {
    const auto& parts = prefab.components;
    const auto part = [&](std::string_view name) {
        return std::ranges::find(parts, name, &scene::PrefabComponent::type);
    };
    if (part("PersonalMount") == parts.end()) return {};
    const auto field = [&](std::string_view name, std::string_view key) {
        const auto c = part(name);
        if (c != parts.end())
            for (const auto& f : c->fields)
                if (f.name == key) return f.value;
        return scene::FieldValue{};
    };
    if (part("Body") == parts.end() || part("Sprite") == parts.end() ||
        part("GraphPlayer") != parts.end() || part("PlayerController") != parts.end() ||
        !field("PlayerControl", "turnAnimator").flag ||
        field("PlayerControl", "strideClip").text.empty())
        return "PersonalMount needs Body, Sprite and directional PlayerControl with strideClip";
    if (field("PersonalMount", "id").text.empty() ||
        !field("PersonalMount", "foot").text.ends_with(".json") ||
        !field("Animator", "sheet").text.ends_with(".json") ||
        !field("Saddle", "rider").text.ends_with(".json") || field("Saddle", "action").text.empty())
        return "PersonalMount needs id, foot, Animator sheet, Saddle rider and action";
    const auto mounted = field("Saddle", "mounted");
    const bool parked = !field("PersonalMount", "parkedMap").text.empty();
    if ((mounted.kind == scene::FieldValue::Kind::Bool && !mounted.flag) != parked)
        return "PersonalMount parking conflicts with Saddle";
    if (parked && (!field("PersonalMount", "horse").text.ends_with(".json") ||
                   field("Animator", "sheet").text != field("PersonalMount", "foot").text ||
                   !(field("PersonalMount", "rideSpeed").number > 0) ||
                   !(field("PersonalMount", "rideHeight").number > 0)))
        return "PersonalMount has invalid parked sheets or dimensions";
    return {};
}

bool onFoot(const entt::registry& registry, entt::entity actor) {
    const auto* mount = registry.try_get<PersonalMount>(actor);
    return mount && mount->parked();
}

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
    const auto clear = [&] {
        if (const auto* own = ctx.registry.try_get<PersonalMount>(actor)) {
            if (!control || own->id.empty() ||
                assets->state(own->foot) != assets::AssetState::Ready)
                return false;
            const auto& foot = assets->get<SpriteSheet>(own->foot);
            for (int i = 0; i < 8; ++i)
                if (foot.findClip(control->strideClip, static_cast<Direction>(i)).clip < 0)
                    return false;
        }
        return roomBeside(ctx, actor, mount, rider, a.direction, *layer, saddle.release);
    };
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
