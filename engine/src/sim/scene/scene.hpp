#pragma once

#include "core/rng.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/fx/palette.hpp"
#include "sim/fx/weather.hpp"
#include "sim/input/actions.hpp"
#include "sim/physics/body.hpp"
#include "sim/physics/physics_world.hpp"
#include "sim/scene/camera_rig.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scheduler.hpp"
#include "sim/scene/tween.hpp"
#include "sim/scene/zones.hpp"
#include "sim/world/tile_map.hpp"

#include <entt/entity/registry.hpp>
#include <entt/signal/dispatcher.hpp>

#include <map>
#include <utility>

#include <glm/vec3.hpp>

#include <cstdint>

namespace obskur::assets {
class AssetManager;
}

namespace obskur::scene {

struct SceneDesc {
    std::uint64_t seed = 1; // seeds the scene's Rng (§3 invariant 5)
};

// Registers every engine component and enum with entt::meta (the Scene constructor calls it;
// tools that read the reflection without a scene, such as obskur_cook tiled-project, call it
// directly). Safe to call repeatedly.
void registerEngineTypes();

// A world of entities and the systems that run on it (ARCHITECTURE.md §7.2–§7.5). Headless:
// the renderer reads it only through extraction (§9.2). The tile map, physics world, camera and
// environment join it in later steps.
//
// One fixed step (step()):
//   1. every Transform is copied to its PreviousTransform;
//   2. the phases run in §7.3 order (the physics phase starts with the scene's own "physics"
//      system: Body velocities go to Box2D, the world steps with the height-aware contact rule,
//      body moves write Transform.x/y, and the vertical solver writes Transform.z, §8);
//      after each phase, queued events are delivered (entt::dispatcher::update, §7.4) and then
//      entities marked with PendingDestroy are destroyed, so event handlers can still read them;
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
    const Rng& rng() const { return rng_; }
    // The actions and axes systems read (§7.6). Starts with input::defaultBindings(); the engine
    // latches it from the devices before each step.
    input::Input& input() { return input_; }
    const input::Input& input() const { return input_; }

    // The Box2D world (§8): bodies follow Body components; terrain walls follow the map.
    physics::PhysicsWorld& physics() { return physics_; }
    const physics::PhysicsWorld& physics() const { return physics_; }

    // The camera rig (§4.7): the engine renders from its interpolated position while it follows
    // an entity. A built-in "camera" system opens the camera phase and steps it.
    CameraRig& camera() { return camera_; }
    const CameraRig& camera() const { return camera_; }

    // The light the lighting pass uses (§9.7); unlit (neutral) until set.
    Environment& environment() { return environment_; }
    const Environment& environment() const { return environment_; }
    // Zones (§10.5, sim/scene/zones.hpp, M8.8), set by the map loader. Setting them updates
    // the zoned environment.
    const std::vector<Zone>& zones() const { return zones_; }
    void setZones(std::vector<Zone> zones);
    // The environment with the zones blended in at zoneFocus(): what rendering, weather and
    // particles use. environment() stays the base that presets, the day cycle and the debug
    // panel change. Updated at the start of each step and by updateZones() (the engine calls
    // it before each frame, so edits show while paused). The base itself when there are no
    // zones.
    const Environment& zonedEnvironment() const { return zones_.empty() ? environment_ : zoned_; }
    void updateZones();
    // The mix of a text field (`ambience`, `music`) at zoneFocus() (zones.hpp zonedMix).
    std::vector<MixEntry> zonedMix(std::string_view field) const {
        return scene::zonedMix(environment_, zones_, zoneFocus(), field);
    }
    // Where zones are weighed: the followed entity's foot, otherwise the ground point (z = 0)
    // under viewCentre().
    glm::vec2 zoneFocus() const;
    // The projected point at the centre of the view (ambient particles spawn around it, M8.1):
    // the camera rig's position while it follows an entity, otherwise the last one set (the
    // engine sets its camera's before each step). Not simulation state: not hashed.
    glm::vec2 viewCentre() const { return camera_.target() ? camera_.position() : viewCentre_; }
    void setViewCentre(glm::vec2 centre) { viewCentre_ = centre; }
    // The weather's particles (sim/fx/weather.hpp, M8.4), stepped with the emitters' in the Fx
    // phase. Visual state: not saved, not hashed.
    fx::WeatherPools& weather() { return weather_; }
    const fx::WeatherPools& weather() const { return weather_; }
    // Palette cycle and swap tables (sim/fx/palette.hpp, M8.6) that sprites and tiles name.
    fx::PaletteTables& palette() { return palette_; }
    const fx::PaletteTables& palette() const { return palette_; }

    // The camera follows e (which needs a Transform) from now on and jumps to it.
    void follow(entt::entity e, FollowDesc desc = {});

    // The physics shapes in the xy box [min, max] for the debug draw (§17): PhysicsWorld's,
    // with each trigger's span and whether a body is inside it.
    void physicsDebugShapes(glm::vec2 min, glm::vec2 max,
                            std::vector<physics::PhysicsWorld::DebugShape>& out) const;

    // The asset manager systems read assets through (the Animator's sheets, §11); the engine
    // sets its own. Null in headless scenes that load nothing.
    const assets::AssetManager* assets() const { return assets_; }
    void setAssets(const assets::AssetManager* assets) { assets_ = assets; }
    // Keeps an asset alive as long as the scene, for assets code loads for it (a demo's
    // sounds) rather than its map or prefabs.
    void holdAsset(assets::AnyHandle handle) { held_.push_back(std::move(handle)); }

    // The tile map (§10.1). Setting it rebuilds every chunk's collision walls (§8.1).
    void setMap(world::TileMap map);
    const world::TileMap& map() const { return map_; }
    // For edits: change cells, then call mapCellChanged for each so the chunks whose walls read
    // the cell (its own and those owning its west and north edges) are rebuilt.
    world::TileMap& mapForEdit() { return map_; }
    void mapCellChanged(glm::ivec2 cell);

    // A new entity with a Transform (and its PreviousTransform) at pos.
    entt::entity spawn(glm::vec3 pos = {0.0f, 0.0f, 0.0f});
    // Marks e for destruction at the end of the current phase, or of the first phase of the next
    // step when called outside step(). Invalid or already marked entities are ignored.
    void destroyLater(entt::entity e);
    // Destroys every entity marked for destruction now. step() calls it after each phase.
    std::size_t flushDestroyed();
    // Moves e to pos without interpolating the jump (sets the previous transform too).
    void teleport(entt::entity e, glm::vec3 pos);

    // Property tweens (§7.5, M9.6), advanced at the end of every step.
    Tweens& tweens() { return tweens_; }

    // Runs one fixed step of dt seconds.
    void step(float dt);
    // Fixed steps run so far.
    std::uint64_t stepCount() const { return steps_; }
#if OBSKUR_EDITOR
    void restoreStepCount(std::uint64_t step) { steps_ = step; }
#endif

private:
    void onTransformConstruct(entt::registry& registry, entt::entity e);
    void onBodyConstruct(entt::registry& registry, entt::entity e);
    void onBodyDestroy(entt::registry& registry, entt::entity e);
    void onTriggerConstruct(entt::registry& registry, entt::entity e);
    void onTriggerDestroy(entt::registry& registry, entt::entity e);
    void onSegmentConstruct(entt::registry& registry, entt::entity e);
    void onSegmentDestroy(entt::registry& registry, entt::entity e);
    void updateTriggers();
    void stepCamera(float dt);
    void stepPhysics(float dt);
    void solveVertical(entt::entity e, Transform& t, physics::Body& b, float dt);
    void rebuildChunkWalls(glm::ivec2 chunk);

    physics::PhysicsWorld physics_; // declared before the registry, so it outlives it
    world::TileMap map_;
    entt::registry registry_;
    entt::dispatcher events_;
    Scheduler systems_;
    Rng rng_;
    input::Input input_;
    CameraRig camera_;
    Tweens tweens_;
    Environment environment_;
    std::vector<Zone> zones_;
    Environment zoned_;
    std::uint64_t steps_ = 0;
    glm::vec2 viewCentre_{0.0f, 0.0f};
    fx::WeatherPools weather_;
    fx::PaletteTables palette_;
    const assets::AssetManager* assets_ = nullptr;
    std::vector<assets::AnyHandle> held_;
    // Trigger–body pairs overlapping in xy, keyed (trigger, visitor), with whether the body is
    // inside the trigger's height span too. Ordered, so events come out in a fixed order.
    std::map<std::pair<std::uint32_t, std::uint32_t>, bool> triggerPairs_;
};

} // namespace obskur::scene
