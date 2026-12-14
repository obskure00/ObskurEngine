#pragma once

#include <entt/core/hashed_string.hpp>
#include <entt/meta/factory.hpp>
#include <entt/meta/meta.hpp>
#include <entt/meta/resolve.hpp>

#include <string_view>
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
    return entt::resolve<T>();
}

// The names of a registered type's fields, in declaration order.
std::vector<std::string_view> fieldNames(const entt::meta_type& type);

// The registered type with this name, or an invalid meta_type.
entt::meta_type findComponent(std::string_view name);

} // namespace obskur::scene

// --- macro machinery: up to 16 fields --------------------------------------------------------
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
#define OBSKUR_PP_PICK(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, _15, _16,      \
                       NAME, ...)                                                                  \
    NAME
#define OBSKUR_PP_FOR_EACH(M, T, ...)                                                              \
    OBSKUR_PP_EXPAND(OBSKUR_PP_PICK(                                                               \
        __VA_ARGS__, OBSKUR_PP_FE_16, OBSKUR_PP_FE_15, OBSKUR_PP_FE_14, OBSKUR_PP_FE_13,           \
        OBSKUR_PP_FE_12, OBSKUR_PP_FE_11, OBSKUR_PP_FE_10, OBSKUR_PP_FE_9, OBSKUR_PP_FE_8,         \
        OBSKUR_PP_FE_7, OBSKUR_PP_FE_6, OBSKUR_PP_FE_5, OBSKUR_PP_FE_4, OBSKUR_PP_FE_3,            \
        OBSKUR_PP_FE_2, OBSKUR_PP_FE_1)(M, T, __VA_ARGS__))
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
