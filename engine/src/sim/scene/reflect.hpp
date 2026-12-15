#pragma once

#include <entt/core/hashed_string.hpp>
#include <entt/core/type_info.hpp>
#include <entt/entity/registry.hpp>
#include <entt/meta/factory.hpp>
#include <entt/meta/meta.hpp>
#include <entt/meta/resolve.hpp>

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// Component reflection (ARCHITECTURE.md §7.2). A component is a plain aggregate struct,
// registered once with
//
//     struct Burning { float dps; int ticks; };
//     OBSKUR_COMPONENT(Burning, dps, ticks)
//
// written in the component's own namespace, after the struct. Tag components without fields use
// OBSKUR_TAG_COMPONENT(Type). The macro only declares; registerComponent<Burning>() puts the type
// and its fields into entt::meta (idempotent), where serialisation, the inspector, Tiled
// properties and Lua find them. Fields keep their declaration order.

namespace obskur::scene {

// What the macros' generated obskurReflect functions call: adds one field to the type's meta.
template <class T>
class ComponentRegistrar {
public:
    explicit ComponentRegistrar(entt::meta_factory<T>& factory) : factory_(&factory) {}

    template <auto Member>
    void data(const char* name) {
        factory_->template data<Member>(name);
    }

private:
    entt::meta_factory<T>* factory_;
};

namespace detail {
// The "emplace" meta function every component gets: adds a filled-in value to an entity (or
// replaces the one it has), so prefabs and map properties can build components through meta.
// The value is complete before it is added, so construction hooks (the scene's Body and Trigger)
// see the final fields.
template <class T>
void emplaceComponent(entt::registry& registry, entt::entity e, const T& value) {
    if constexpr (std::is_empty_v<T>) {
        (void)value;
        registry.emplace_or_replace<T>(e);
    } else {
        registry.emplace_or_replace<T>(e, value);
    }
}
template <class E>
entt::meta_any makeEnum(std::int64_t value) {
    return entt::meta_any{static_cast<E>(value)};
}
void addEnum(entt::id_type type, std::string_view name,
             std::vector<std::pair<std::string, std::int64_t>> values,
             entt::meta_any (*make)(std::int64_t));
void addComponent(entt::id_type type);
} // namespace detail

// The id of the "emplace" meta function (see registerComponent).
inline constexpr entt::id_type kEmplaceFunc = entt::hashed_string::value("emplace");

// Names an enum's values for prefabs, Tiled properties and the generated Tiled project
// (§13.1). Safe to call repeatedly.
template <class E>
void registerEnum(std::string_view name,
                  std::initializer_list<std::pair<std::string_view, E>> values) {
    std::vector<std::pair<std::string, std::int64_t>> list;
    for (const auto& [n, v] : values)
        list.emplace_back(std::string(n), static_cast<std::int64_t>(v));
    detail::addEnum(entt::type_hash<E>::value(), name, std::move(list), &detail::makeEnum<E>);
}

struct EnumInfo {
    std::string name;
    std::vector<std::pair<std::string, std::int64_t>> values;
    entt::meta_any (*make)(std::int64_t) = nullptr; // a value of the enum type

    // The value named `name`, or nullopt.
    std::optional<std::int64_t> find(std::string_view valueName) const;
};
// The names registered for an enum type, or null.
const EnumInfo* enumInfo(const entt::meta_type& type);
// Every registered enum, by name.
std::vector<const EnumInfo*> registeredEnums();
// Every registered component type, by name.
std::vector<entt::meta_type> registeredComponents();

// Adds `value` (a component of a registered type) to e, replacing the one e has, through the
// type's "emplace" meta function. False for unregistered types.
bool emplaceComponent(entt::registry& registry, entt::entity e, const entt::meta_any& value);

// True for types declared with OBSKUR_COMPONENT or OBSKUR_TAG_COMPONENT.
template <class T>
concept ReflectedComponent = requires(T* p) {
    { obskurComponentName(p) };
};

// Registers T and its fields with entt::meta and returns its meta type. Safe to call repeatedly.
template <ReflectedComponent T>
entt::meta_type registerComponent() {
    const char* name = obskurComponentName(static_cast<T*>(nullptr));
    entt::meta_factory<T> factory{};
    factory.type(entt::hashed_string::value(name), name);
    ComponentRegistrar<T> registrar(factory);
    obskurReflect(static_cast<T*>(nullptr), registrar);
    factory.template func<&detail::emplaceComponent<T>>(kEmplaceFunc, "emplace");
    detail::addComponent(entt::type_hash<T>::value());
    return entt::resolve<T>();
}

namespace detail {
void addAssetField(entt::id_type type, std::string_view field);
}
// Marks a component field (an assets::AssetId) as an asset reference: prefabs and Tiled write
// it as a file path (§7.5, §13.1).
template <class T>
void markAssetField(std::string_view field) {
    detail::addAssetField(entt::type_hash<T>::value(), field);
}
bool isAssetField(const entt::meta_type& type, std::string_view field);

// The names of a registered type's fields, in declaration order.
std::vector<std::string_view> fieldNames(const entt::meta_type& type);

// The registered type with this name, or an invalid meta_type.
entt::meta_type findComponent(std::string_view name);

} // namespace obskur::scene

// --- macro machinery: up to 32 fields --------------------------------------------------------
// OBSKUR_PP_EXPAND makes MSVC's traditional preprocessor split __VA_ARGS__ like the others do.
#define OBSKUR_PP_EXPAND(x) x
#define OBSKUR_PP_FE_1(M, T, a) M(T, a)
#define OBSKUR_PP_FE_2(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_1(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_3(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_2(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_4(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_3(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_5(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_4(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_6(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_5(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_7(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_6(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_8(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_7(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_9(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_8(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_10(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_9(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_11(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_10(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_12(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_11(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_13(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_12(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_14(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_13(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_15(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_14(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_16(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_15(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_17(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_16(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_18(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_17(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_19(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_18(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_20(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_19(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_21(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_20(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_22(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_21(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_23(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_22(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_24(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_23(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_25(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_24(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_26(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_25(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_27(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_26(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_28(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_27(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_29(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_28(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_30(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_29(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_31(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_30(M, T, __VA_ARGS__))
#define OBSKUR_PP_FE_32(M, T, a, ...) M(T, a) OBSKUR_PP_EXPAND(OBSKUR_PP_FE_31(M, T, __VA_ARGS__))
#define OBSKUR_PP_PICK(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16, _17, \
                       _18, _19, _20, _21, _22, _23, _24, _25, _26, _27, _28, _29, _30, _31, _32,  \
                       NAME, ...)                                                                  \
    NAME
#define OBSKUR_PP_FOR_EACH(M, T, ...)                                                              \
    OBSKUR_PP_EXPAND(OBSKUR_PP_PICK(                                                               \
        __VA_ARGS__, OBSKUR_PP_FE_32, OBSKUR_PP_FE_31, OBSKUR_PP_FE_30, OBSKUR_PP_FE_29,           \
        OBSKUR_PP_FE_28, OBSKUR_PP_FE_27, OBSKUR_PP_FE_26, OBSKUR_PP_FE_25, OBSKUR_PP_FE_24,       \
        OBSKUR_PP_FE_23, OBSKUR_PP_FE_22, OBSKUR_PP_FE_21, OBSKUR_PP_FE_20, OBSKUR_PP_FE_19,       \
        OBSKUR_PP_FE_18, OBSKUR_PP_FE_17, OBSKUR_PP_FE_16, OBSKUR_PP_FE_15, OBSKUR_PP_FE_14,       \
        OBSKUR_PP_FE_13, OBSKUR_PP_FE_12, OBSKUR_PP_FE_11, OBSKUR_PP_FE_10, OBSKUR_PP_FE_9,        \
        OBSKUR_PP_FE_8, OBSKUR_PP_FE_7, OBSKUR_PP_FE_6, OBSKUR_PP_FE_5, OBSKUR_PP_FE_4,            \
        OBSKUR_PP_FE_3, OBSKUR_PP_FE_2, OBSKUR_PP_FE_1)(M, T, __VA_ARGS__))
#define OBSKUR_PP_REFLECT_FIELD(T, member) registrar.template data<&T::member>(#member);

#define OBSKUR_COMPONENT(Type, ...)                                                                \
    [[maybe_unused]] inline const char* obskurComponentName(Type*) {                               \
        return #Type;                                                                              \
    }                                                                                              \
    [[maybe_unused]] inline void obskurReflect(                                                    \
        Type*, ::obskur::scene::ComponentRegistrar<Type>& registrar) {                             \
        OBSKUR_PP_FOR_EACH(OBSKUR_PP_REFLECT_FIELD, Type, __VA_ARGS__)                             \
    }

#define OBSKUR_TAG_COMPONENT(Type)                                                                 \
    [[maybe_unused]] inline const char* obskurComponentName(Type*) {                               \
        return #Type;                                                                              \
    }                                                                                              \
    [[maybe_unused]] inline void obskurReflect(Type*, ::obskur::scene::ComponentRegistrar<Type>&) {}
