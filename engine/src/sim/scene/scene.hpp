#pragma once

#include "core/rng.hpp"
#include "sim/input/actions.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scheduler.hpp"

#include <entt/entity/registry.hpp>
#include <entt/signal/dispatcher.hpp>

#include <glm/vec3.hpp>

#include <cstdint>

namespace obskur::scene {

struct SceneDesc {
    std::uint64_t seed = 1; // seeds the scene's Rng (§3 invariant 5)
};

// A world of entities and the systems that run on it (ARCHITECTURE.md §7.2–§7.5). Headless:
// the renderer reads it only through extraction (§9.2). The tile map, physics world, camera and
// environment join it in later steps.
//
// One fixed step (step()):
//   1. every Transform is copied to its PreviousTransform;
//   2. the phases run in §7.3 order; after each phase, queued events are delivered
//      (entt::dispatcher::update, §7.4) and then entities marked with PendingDestroy are
//      destroyed, so event handlers can still read them;
//   3. the step counter advances.
class Scene {
public:
    explicit Scene(SceneDesc desc = {});
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
    ~Scene();

    entt::registry& registry() { return registry_; }
    const entt::registry& registry() const { return registry_; }
    entt::dispatcher& events() { return events_; }
    Scheduler& systems() { return systems_; }
    Rng& rng() { return rng_; }
    // The actions and axes systems read (§7.6). Starts with input::defaultBindings(); the engine
    // latches it from the devices before each step.
    input::Input& input() { return input_; }
    const input::Input& input() const { return input_; }

    // A new entity with a Transform (and its PreviousTransform) at pos.
    entt::entity spawn(glm::vec3 pos = {0.0f, 0.0f, 0.0f});
    // Marks e for destruction at the end of the current phase, or of the first phase of the next
    // step when called outside step(). Invalid or already marked entities are ignored.
    void destroyLater(entt::entity e);
    // Destroys every entity marked for destruction now. step() calls it after each phase.
    std::size_t flushDestroyed();
    // Moves e to pos without interpolating the jump (sets the previous transform too).
    void teleport(entt::entity e, glm::vec3 pos);

    // Runs one fixed step of dt seconds.
    void step(float dt);
    // Fixed steps run so far.
    std::uint64_t stepCount() const { return steps_; }

private:
    void onTransformConstruct(entt::registry& registry, entt::entity e);

    entt::registry registry_;
    entt::dispatcher events_;
    Scheduler systems_;
    Rng rng_;
    input::Input input_;
    std::uint64_t steps_ = 0;
};

} // namespace obskur::scene
