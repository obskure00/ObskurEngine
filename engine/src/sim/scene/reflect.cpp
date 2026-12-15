#include "sim/scene/reflect.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace obskur::scene {

std::vector<std::string_view> fieldNames(const entt::meta_type& type) {
    std::vector<std::string_view> names;
    if (!type) return names;
    for (auto&& [id, data] : type.data()) names.push_back(data.name());
    return names;
}

namespace {
std::map<entt::id_type, EnumInfo>& enums() {
    static std::map<entt::id_type, EnumInfo> table;
    return table;
}
std::set<std::pair<entt::id_type, std::string>>& assetFields() {
    static std::set<std::pair<entt::id_type, std::string>> set;
    return set;
}
std::set<entt::id_type>& components() {
    static std::set<entt::id_type> set;
    return set;
}
} // namespace

namespace detail {
void addEnum(entt::id_type type, std::string_view name,
             std::vector<std::pair<std::string, std::int64_t>> values,
             entt::meta_any (*make)(std::int64_t)) {
    enums()[type] = EnumInfo{std::string(name), std::move(values), make};
}
void addAssetField(entt::id_type type, std::string_view field) {
    assetFields().emplace(type, std::string(field));
}
void addComponent(entt::id_type type) {
    components().insert(type);
}
} // namespace detail

std::optional<std::int64_t> EnumInfo::find(std::string_view valueName) const {
    for (const auto& [n, v] : values) {
        if (n == valueName) return v;
    }
    return std::nullopt;
}

bool isAssetField(const entt::meta_type& type, std::string_view field) {
    return type && assetFields().contains({type.info().hash(), std::string(field)});
}

const EnumInfo* enumInfo(const entt::meta_type& type) {
    if (!type) return nullptr;
    const auto it = enums().find(type.info().hash());
    return it == enums().end() ? nullptr : &it->second;
}

std::vector<const EnumInfo*> registeredEnums() {
    std::vector<const EnumInfo*> out;
    for (const auto& [id, info] : enums()) out.push_back(&info);
    std::sort(out.begin(), out.end(),
              [](const EnumInfo* a, const EnumInfo* b) { return a->name < b->name; });
    return out;
}

std::vector<entt::meta_type> registeredComponents() {
    std::vector<entt::meta_type> out;
    for (const entt::id_type id : components()) {
        for (auto&& [key, type] : entt::resolve()) {
            if (type.info().hash() == id) out.push_back(type);
        }
    }
    std::sort(out.begin(), out.end(), [](const entt::meta_type& a, const entt::meta_type& b) {
        return std::string_view(a.name()) < std::string_view(b.name());
    });
    return out;
}

bool emplaceComponent(entt::registry& registry, entt::entity e, const entt::meta_any& value) {
    const entt::meta_type type = value.type();
    if (!type) return false;
    const entt::meta_func func = type.func(kEmplaceFunc);
    if (!func) return false;
    return static_cast<bool>(func.invoke({}, entt::forward_as_meta(registry), e, value.as_ref()));
}

entt::meta_type findComponent(std::string_view name) {
    return entt::resolve(entt::hashed_string::value(name.data(), name.size()));
}

} // namespace obskur::scene
