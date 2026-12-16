#include "sim/scene/tween.hpp"

#include "sim/scene/reflect.hpp"

#include <glm/ext/vector_uint1_sized.hpp>
#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace obskur::scene {
namespace {

// A field's value as up to four floats, or nullopt for types that do not tween.
std::optional<glm::vec4> toVec(const entt::meta_any& v) {
    if (auto* f = v.try_cast<const float>()) return glm::vec4{*f, 0.0f, 0.0f, 0.0f};
    if (auto* i = v.try_cast<const int>()) return glm::vec4{float(*i), 0.0f, 0.0f, 0.0f};
    if (auto* a = v.try_cast<const glm::vec2>()) return glm::vec4{*a, 0.0f, 0.0f};
    if (auto* b = v.try_cast<const glm::vec3>()) return glm::vec4{*b, 0.0f};
    if (auto* c = v.try_cast<const glm::vec4>()) return *c;
    if (auto* d = v.try_cast<const glm::ivec2>()) return glm::vec4{glm::vec2(*d), 0.0f, 0.0f};
    if (auto* e = v.try_cast<const glm::u8vec4>()) return glm::vec4(*e);
    return std::nullopt;
}

// Writes x into a field of v's type.
entt::meta_any fromVec(const entt::meta_any& like, glm::vec4 x) {
    const auto r = [](float f) { return static_cast<int>(std::lround(f)); };
    if (like.try_cast<const float>()) return entt::meta_any{x.x};
    if (like.try_cast<const int>()) return entt::meta_any{r(x.x)};
    if (like.try_cast<const glm::vec2>()) return entt::meta_any{glm::vec2(x)};
    if (like.try_cast<const glm::vec3>()) return entt::meta_any{glm::vec3(x)};
    if (like.try_cast<const glm::vec4>()) return entt::meta_any{x};
    if (like.try_cast<const glm::ivec2>()) return entt::meta_any{glm::ivec2{r(x.x), r(x.y)}};
    if (like.try_cast<const glm::u8vec4>()) {
        const auto b = [&](float f) { return static_cast<std::uint8_t>(std::clamp(r(f), 0, 255)); };
        return entt::meta_any{glm::u8vec4{b(x.x), b(x.y), b(x.z), b(x.w)}};
    }
    return {};
}

// The component instance of type on e, as a meta reference, or an empty any.
entt::meta_any instanceOf(entt::registry& registry, entt::entity e, const entt::meta_type& type) {
    if (!registry.valid(e)) return {};
    auto* storage = registry.storage(type.info().hash());
    if (storage == nullptr || !storage->contains(e)) return {};
    void* element = storage->value(e);
    if (element == nullptr) return {};
    return type.from_void(element);
}

} // namespace

float ease(Ease e, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (e) {
    case Ease::Linear:
        return t;
    case Ease::InQuad:
        return t * t;
    case Ease::OutQuad:
        return t * (2.0f - t);
    case Ease::InOutQuad:
        return t < 0.5f ? 2.0f * t * t : 1.0f - 2.0f * (1.0f - t) * (1.0f - t);
    case Ease::InCubic:
        return t * t * t;
    case Ease::OutCubic: {
        const float u = 1.0f - t;
        return 1.0f - u * u * u;
    }
    case Ease::InOutCubic: {
        if (t < 0.5f) return 4.0f * t * t * t;
        const float u = 2.0f - 2.0f * t;
        return 1.0f - u * u * u / 2.0f;
    }
    case Ease::OutBack: {
        constexpr float c1 = 1.70158f, c3 = c1 + 1.0f;
        const float u = t - 1.0f;
        return 1.0f + c3 * u * u * u + c1 * u * u;
    }
    case Ease::Step:
        return t >= 1.0f ? 1.0f : 0.0f;
    }
    return t;
}

Tweens::Id Tweens::field(entt::entity e, std::string_view component, std::string_view name,
                         glm::vec4 to, TweenOptions options) {
    const entt::meta_type type = findComponent(component);
    if (!type) return kNone;
    const entt::id_type data = entt::hashed_string::value(std::string(name).c_str());
    const entt::meta_data meta = type.data(data);
    if (!meta) return kNone;
    Tween t;
    t.id = next_++;
    t.entity = e;
    t.type = type;
    t.data = data;
    t.to = to;
    t.options = std::move(options);
    tweens_.push_back(std::move(t));
    return tweens_.back().id;
}

Tweens::Id Tweens::value(float* v, float to, TweenOptions options) {
    if (v == nullptr) return kNone;
    Tween t;
    t.id = next_++;
    t.target = v;
    t.to = {to, 0.0f, 0.0f, 0.0f};
    t.options = std::move(options);
    tweens_.push_back(std::move(t));
    return tweens_.back().id;
}

void Tweens::cancel(Id id) {
    std::erase_if(tweens_, [id](const Tween& t) { return t.id == id; });
}

void Tweens::cancel(entt::entity e) {
    std::erase_if(tweens_, [e](const Tween& t) { return t.target == nullptr && t.entity == e; });
}

bool Tweens::running(Id id) const {
    return std::any_of(tweens_.begin(), tweens_.end(), [id](const Tween& t) { return t.id == id; });
}

void Tweens::step(entt::registry& registry, float dt) {
    std::vector<std::function<void()>> done;
    // New tweens added by callbacks run from the next step.
    const std::size_t count = tweens_.size();
    std::vector<Id> finished;
    for (std::size_t i = 0; i < count; ++i) {
        Tween& t = tweens_[i];
        t.elapsed += dt;
        if (t.elapsed < t.options.delay) continue;
        entt::meta_any instance;
        entt::meta_data meta;
        if (t.target == nullptr) {
            const entt::meta_type& type = t.type;
            instance = instanceOf(registry, t.entity, type);
            meta = type.data(t.data);
            if (!instance || !meta) {
                finished.push_back(t.id); // the entity or component is gone
                continue;
            }
        }
        if (!t.started) {
            if (t.target != nullptr) {
                t.from = {*t.target, 0.0f, 0.0f, 0.0f};
            } else if (const auto v = toVec(meta.get(instance))) {
                t.from = *v;
            } else {
                finished.push_back(t.id);
                continue;
            }
            t.started = true;
        }
        const float seconds = std::max(t.options.seconds, 1e-6f);
        float local = (t.elapsed - t.options.delay) / seconds;
        bool end = false;
        switch (t.options.repeat) {
        case Repeat::Once:
            end = local >= 1.0f - 1e-4f; // fixed steps add up to just under the length
            local = std::min(local, 1.0f);
            break;
        case Repeat::Loop:
            local = local - std::floor(local);
            break;
        case Repeat::PingPong: {
            const float m = std::fmod(local, 2.0f);
            local = m <= 1.0f ? m : 2.0f - m;
            break;
        }
        }
        const float k = ease(t.options.ease, local);
        const glm::vec4 x = t.from + (t.to - t.from) * k;
        if (t.target != nullptr) {
            *t.target = x.x;
        } else {
            const entt::meta_any written = fromVec(meta.get(instance), end ? t.to : x);
            if (written) meta.set(instance, written);
        }
        if (end) {
            finished.push_back(t.id);
            if (t.options.onDone) done.push_back(t.options.onDone);
        }
    }
    std::erase_if(tweens_, [&](const Tween& t) {
        return std::find(finished.begin(), finished.end(), t.id) != finished.end();
    });
    for (auto& f : done) f();
}

} // namespace obskur::scene
