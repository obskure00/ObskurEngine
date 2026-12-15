#include "sim/scene/state_hash.hpp"

#include "core/hash.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <vector>

namespace obskur::scene {

std::uint64_t stateHash(const Scene& scene) {
    Fnv1a64 h;
    h.u64(scene.stepCount());
    const Rng& rng = scene.rng();
    h.u64(rng.state());
    h.u64(rng.increment());
    h.f32(scene.environment().timeOfDay); // the world clock
    const entt::registry& reg = scene.registry();
    std::vector<entt::entity> entities;
    for (const entt::entity e : reg.view<const Transform>()) entities.push_back(e);
    std::sort(entities.begin(), entities.end());
    for (const entt::entity e : entities) {
        h.u32(static_cast<std::uint32_t>(entt::to_integral(e)));
        const Transform& t = reg.get<Transform>(e);
        h.f32(t.x);
        h.f32(t.y);
        h.f32(t.z);
        if (const auto* b = reg.try_get<physics::Body>(e)) {
            h.f32(b->velocity.x);
            h.f32(b->velocity.y);
            h.f32(b->vz);
            h.u32(b->onGround ? 1u : 0u);
        }
    }
    const CameraRig& cam = scene.camera();
    h.f32(cam.position().x);
    h.f32(cam.position().y);
    return h.value();
}

} // namespace obskur::scene
