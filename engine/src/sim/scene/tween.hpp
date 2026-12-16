#pragma once

// Property tweens (ARCHITECTURE.md §7.5, §11, roadmap M9.6). A tween eases a value from where it
// is to a target over a time:
// - a component field, named through meta reflection ("Transform", "z"; "Sprite", "tint"), on
//   an entity: the start value is read when the tween starts (after its delay), and the tween
//   ends quietly if the entity or the component goes away;
// - a plain float the caller owns (UI values, transition amounts).
// Fields of type float, int, glm::vec2/3/4, glm::ivec2 and glm::u8vec4 tween component-wise
// (integers round). Tweens run on fixed steps, so they replay exactly.

#include <entt/entity/registry.hpp>
#include <entt/meta/meta.hpp>

#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {

enum class Ease : std::uint8_t {
    Linear,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
    InOutCubic,
    OutBack,
    Step, // holds the start value, jumps at the end
};
float ease(Ease e, float t);

enum class Repeat : std::uint8_t {
    Once,
    Loop,     // starts over from the start value
    PingPong, // goes back and forth
};

struct TweenOptions {
    float seconds = 0.5f;
    Ease ease = Ease::InOutQuad;
    float delay = 0.0f;
    Repeat repeat = Repeat::Once;
    std::function<void()> onDone{}; // when a Once tween ends (not when cancelled)
};

class Tweens {
public:
    using Id = std::uint32_t;
    static constexpr Id kNone = 0;

    // Tweens component.field of e to `to` (as many components as the field has). kNone if the
    // component or field is unknown or of a type that does not tween.
    Id field(entt::entity e, std::string_view component, std::string_view field, glm::vec4 to,
             TweenOptions options = {});
    // Tweens *value (which must outlive the tween or be cancelled) to `to`.
    Id value(float* value, float to, TweenOptions options = {});

    void cancel(Id id);
    // Cancels every tween on e.
    void cancel(entt::entity e);
    void clear() { tweens_.clear(); }
    bool running(Id id) const;
    std::size_t size() const { return tweens_.size(); }

    // Advances every tween by dt seconds and writes the values.
    void step(entt::registry& registry, float dt);

private:
    struct Tween {
        Id id = kNone;
        entt::entity entity = entt::null;
        entt::meta_type type{};   // the component's meta type
        entt::id_type data = 0;   // the field's id
        float* target = nullptr;  // a plain value instead
        glm::vec4 from{0.0f};
        glm::vec4 to{0.0f};
        float elapsed = 0.0f;
        bool started = false;
        TweenOptions options;
    };
    std::vector<Tween> tweens_;
    Id next_ = 1;
};

} // namespace obskur::scene
