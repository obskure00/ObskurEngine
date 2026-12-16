#pragma once

// Entity ids as scripts see them: the entity's integral value, checked against the registry.
// Shared by the files that build the script API (script_api.cpp, script_api_rpg.cpp).

#include <entt/entity/entity.hpp>
#include <entt/entity/registry.hpp>
#include <sol/sol.hpp>

#include <optional>

namespace obskur::script {

inline std::optional<entt::entity> toEntity(const entt::registry& reg, lua_Integer id) {
    if (id < 0 || id > static_cast<lua_Integer>(entt::to_integral(entt::entity{entt::null}))) {
        return std::nullopt;
    }
    const auto e = entt::entity{static_cast<entt::id_type>(id)};
    if (!reg.valid(e)) return std::nullopt;
    return e;
}

inline lua_Integer toId(entt::entity e) {
    return static_cast<lua_Integer>(entt::to_integral(e));
}

} // namespace obskur::script
