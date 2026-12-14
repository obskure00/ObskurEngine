#include "sim/scene/reflect.hpp"

namespace obskur::scene {

std::vector<std::string_view> fieldNames(const entt::meta_type& type) {
    std::vector<std::string_view> names;
    if (!type) return names;
    for (auto&& [id, data] : type.data()) names.push_back(data.name());
    return names;
}

entt::meta_type findComponent(std::string_view name) {
    return entt::resolve(entt::hashed_string::value(name.data(), name.size()));
}

} // namespace obskur::scene
