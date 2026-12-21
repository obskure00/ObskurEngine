#pragma once

#include <entt/entity/registry.hpp>

namespace obskur::rpg {

// Encounter-only, deliberately absent from prefab reflection and campaign saves.
// One instigator per provoked actor. Remove the component to calm the actor.
struct Provoked {
    entt::entity by = entt::null;
};

inline bool temporarilyHostile(const entt::registry& reg, entt::entity a, entt::entity b) {
    if (a == b || !reg.valid(a) || !reg.valid(b)) return false;
    const auto* first = reg.try_get<Provoked>(a);
    const auto* second = reg.try_get<Provoked>(b);
    return (first && first->by == b) || (second && second->by == a);
}

} // namespace obskur::rpg
