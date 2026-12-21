#include "app/checkpoint.hpp"
#include "app/engine.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/status.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/shadow.hpp"
namespace obskur {
namespace {
// Keep component storage and construction hooks intact. If the set of owners has
// changed, reloading the map and party is safer than reviving stale handles.
template <class T>
struct Pool {
    std::vector<std::pair<entt::entity, T>> values;
    explicit Pool(entt::registry& reg) {
        for (auto [entity, component] : reg.view<T>().each())
            values.emplace_back(entity, component);
    }
    bool matches(entt::registry& reg) const {
        if (reg.view<T>().size() != values.size()) return false;
        for (auto& entry : values)
            if (!reg.valid(entry.first) || !reg.all_of<T>(entry.first)) return false;
        return true;
    }
    void restore(entt::registry& reg) const {
        for (auto& [entity, value] : values) reg.get<T>(entity) = value;
    }
};
template <class... Ts>
std::function<bool()> capture(Engine& e) {
    auto& scene = e.scene();
    auto& reg = scene.registry();
    std::vector<physics::BodyHandle> bodies;
    for (auto [actor, b] : reg.view<physics::Body>().each()) bodies.push_back(b.handle);
    auto reset = scene.physics().checkpoint(bodies);
    if (!reset) return {};
    return [&e, reset = std::move(reset), data = std::tuple{Pool<Ts>(reg)...},
            world = e.world().toJson(), step = scene.stepCount(), rng = scene.rng(),
            camera = scene.camera(), environment = scene.environment()] {
        auto& current = e.scene();
        auto& target = current.registry();
        if (!std::apply([&](auto&... p) { return (p.matches(target) && ...); }, data) || !reset())
            return false;
        current.events().clear();
        std::apply([&](auto&... p) { (p.restore(target), ...); }, data);
        current.camera() = camera;
        current.environment() = environment;
        current.rng() = rng;
        current.restoreStepCount(step);
        return e.world().fromJson(world);
    };
}
} // namespace
std::function<bool()> checkpoint(Engine& e) {
    return capture<scene::Transform, scene::PreviousTransform, physics::Body, scene::Sprite,
                   scene::PlayerControl, scene::BlobShadow, scene::SpriteLayers, anim::Animator,
                   anim::Saddle, anim::PersonalMount, rpg::Stats, rpg::Statuses, rpg::Inventory,
                   rpg::Equipment, rpg::PlayerController, rpg::Chest, rpg::Abilities, rpg::NavMover,
                   rpg::Brain>(e);
}
} // namespace obskur
