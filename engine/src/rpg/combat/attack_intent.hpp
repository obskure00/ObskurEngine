#pragma once

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec3.hpp>

#include <string>

namespace obskur::rpg {

// Snapshot the ground target when the brain commits. Moving away must not drag
// the warning or the eventual area hit along with the intended victim.
struct AttackIntent {
    entt::entity target = entt::null;
    std::string brain;
    glm::vec3 origin{};
    glm::vec3 aim{};
    glm::vec3 center{};
    float radius = 0.0f; // actual area radius, before expanding by a victim's body
    float projectileRadius = 0.0f;
    bool melee = false;
    bool area = false;
    bool projectile = false;
};

class AbilitySystem;
void checkAttacks(entt::registry& reg, AbilitySystem& abilities);

} // namespace obskur::rpg
