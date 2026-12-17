#pragma once

// Script components, their lifecycle and the engine API they see (ARCHITECTURE.md §14, roadmap
// M10.4–M10.5). An entity with a Script runs a Lua file in its own environment (globals
// readable, its top-level names its own). The file may define
//
//     function on_spawn(self)               -- once, in the first step the entity has the Script
//     function on_update(self, dt)          -- every fixed step (Script phase), after on_spawn
//     function on_event(self, name, value)  -- an event emitted in an earlier step
//     function on_trigger_enter(self, other) -- a body entered the entity's Trigger (and
//     function on_trigger_exit(self, other)  --   left it) in the previous step
//     function on_interact(self, actor)     -- an actor used the entity's Interactable (M12.3)
//                                           --   in the previous step
//     function on_destroy(self)             -- when the Script or the entity goes
//     function on_reload(self)              -- after the file was edited and ran again
//
// Every callback runs as a coroutine, so it may wait: the host resumes it once per fixed step
// until it returns (on_destroy cannot wait; its coroutine is dropped). `start(fn, ...)` runs
// more coroutines for the same entity. Instances run in entity order and coroutines in the
// order they started, so a step is deterministic. A script that fails (does not load, errors
// or runs out of instructions) is logged once and stops running until it is reloaded.
//
// The API (script_api.cpp has the details):
//   self, entity(id), spawn(prefab, x, y, z), find(name): entity handles, with
//     e.id, e:valid(), e:has("Sprite"), e:get("Light"), e:set("Light", "radius", 40),
//     e:position(), e:set_position(x, y, z), e:teleport(x, y, z), e:name(), e:destroy(), and
//     components through meta: e.Transform.x, e.Light.radius = 40
//   world.flag(key), world.set_flag(key, on), world.get(key), world.set(key, value),
//     world.add(key [, by]), world.time(); e:remove_for_good() (stays gone after a map reload)
//   input.down(action), input.pressed(action); audio.play(path); scene.change(map, spawn),
//     scene.spawn_point(name) (x, y, z or nil), scene.step(), scene.dt();
//     events.emit(name, value)
//   wait(seconds), wait_until(fn), wait_steps(n), say(text [, seconds]),
//     move_to(entity, x, y [, speed]), start(fn, ...)
//   brains.state(name, {group=, enter=, update=, exit=}) adds a custom brain state (M13.3);
//     brains.target(e), brains.state_of(e), brains.move_to(e, x, y [, z]), brains.stop(e),
//     brains.arrived(e)

#include "script/lua_runtime.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/registry.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {
class AssetManager;
class Vfs;
} // namespace obskur::assets
namespace obskur::rpg {
class AbilitySystem;
class QuestTracker;
class BrainSystem;
class ItemLibrary;
class WorldState;
struct Interacted;
} // namespace obskur::rpg
namespace obskur::physics {
struct TriggerEnter;
struct TriggerExit;
} // namespace obskur::physics
namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::script {

struct Script {
    std::string path; // a virtual path, e.g. "scripts/door.lua"
    bool enabled = true;
};
OBSKUR_COMPONENT(Script, path, enabled)

// What scripts reach beyond the scene; the Engine fills it in. Missing functions make the
// matching Lua calls do nothing.
struct HostServices {
    // Loads the asset fields of spawned prefabs and component edits; reads asset paths.
    assets::AssetManager* assets = nullptr;
    std::function<void(std::string_view path)> playSound;
    std::function<void(std::string_view map, std::string_view spawn)> changeScene;
    // The world state (M11.3) behind the `world` module and e:remove_for_good(); null hides them.
    rpg::WorldState* world = nullptr;
    // A line of dialogue said by speaker (entt::null when no entity says it); empty text ends it.
    std::function<void(entt::entity speaker, std::string_view text)> say;
    // Switches the locale (M11.4) for locale.set; false for an unknown one.
    std::function<bool(std::string_view locale)> setLocale;
    // The position of the current map's spawn point with this name (scene.spawn_point).
    std::function<std::optional<glm::vec3>(std::string_view name)> spawnPoint;
    // The brains behind the `brains` module (M13.3); custom states that scripts add are removed
    // when the host goes. Null hides the module's effects.
    rpg::BrainSystem* brains = nullptr;
    // The item definitions behind inventory.add and inventory.use (null: those do nothing) and
    // the abilities behind abilities.use. The `stats` module needs neither.
    const rpg::ItemLibrary* items = nullptr;
    rpg::AbilitySystem* abilities = nullptr;
    // The quests behind the `quests` module (M14.3); null hides its effects.
    rpg::QuestTracker* quests = nullptr;
    std::function<bool(std::string_view, entt::entity, std::string_view, float, float, float)>
        cue{};
};

class ScriptHost {
public:
    // Reads script files through vfs (which must outlive the host).
    explicit ScriptHost(const assets::Vfs& vfs, RuntimeDesc desc = {});
    ~ScriptHost();
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;

    LuaRuntime& runtime() { return runtime_; }
    void setItems(const rpg::ItemLibrary* items) { services_.items = items; }
    void setServices(HostServices services) { services_ = std::move(services); }
    // The services in place, for a game to add the systems it makes after the engine starts.
    HostServices& services() { return services_; }

    // Queues an event: every script's on_event(self, name, value) gets it in the next step.
    void emit(std::string_view name, std::string_view value = {});
    // Runs a chunk as a coroutine owned by no entity (a cutscene from C++ or the console); it is
    // resumed every step from the next one on. False (logged, *error) if it does not compile or
    // fails before its first wait.
    bool startChunk(std::string_view code, std::string_view name, std::string* error = nullptr);
    // Coroutines waiting to be resumed, of every instance and of no entity.
    std::size_t taskCount() const;

    // Hot reload (M10.6): runs the files of instances whose script changed on disk again, in
    // the instance's own environment, so its state stays (write `count = count or 0` to keep a
    // value; plain assignments start over) and the new functions take over at their next call.
    // Waiting coroutines run on in their old code. on_reload(self) follows. A file that does not
    // compile or fails leaves the running version (logged); a failed instance starts afresh.
    // Returns the number of instances reloaded.
    std::size_t reloadChanged();
    bool reload(entt::entity e);

    // The console's Lua line (M10.6): an expression prints its values ("= 3"), a statement runs;
    // either may wait, and then goes on as a coroutine owned by no entity. The reply, or the
    // error, is in *output.
    bool repl(std::string_view line, std::string* output);

    // Runs the scene's scripts from now on: a "scripts" system in the Script phase and the
    // destroy hook. One scene at a time; attaching another detaches the first (its instances
    // get on_destroy).
    void attach(scene::Scene& scene);
    void detach();

    // Live instances (started scripts), and those stopped by an error.
    std::size_t instanceCount() const { return instances_.size(); }
    std::size_t failedCount() const;
    // The environment of an entity's script instance (tests, the console), or nil.
    sol::object environment(entt::entity e);

private:
    struct Task {
        sol::thread thread;
        std::uint64_t born = 0; // the update it started in: resumed from the next one on
    };
    struct Instance {
        std::string path;
        sol::table env;
        sol::table self;
        std::vector<Task> tasks;
        bool failed = false;
        std::int64_t modified = -1; // the file's time when it was loaded
    };
    struct Event {
        std::string name;
        sol::object value;
    };
    struct TriggerHit {
        bool enter = true;
        entt::entity trigger = entt::null;
        entt::entity visitor = entt::null;
    };
    // Who the running Lua code belongs to (say's speaker, start's owner).
    struct Owner {
        Instance* instance = nullptr;
        entt::entity entity = entt::null;
    };

    void installApi(); // script_api.cpp
    void installRpgApi(sol::table& host); // script_api_rpg.cpp
    void update(scene::SystemContext& ctx);
    void onDestroy(entt::registry& registry, entt::entity e);
    void onTriggerEnter(const physics::TriggerEnter& hit);
    void onTriggerExit(const physics::TriggerExit& hit);
    void onInteracted(const rpg::Interacted& hit);
    void finish(entt::entity e, Instance& instance);
    // Calls env[name](self, args...) as a coroutine when it is a function; on an error the
    // instance fails. Returns false if it failed.
    template <class... Args>
    bool callHook(entt::entity e, Instance& instance, const char* name, Args&&... args);
    // Starts fn(args already pushed onto the thread) and keeps it in tasks if it waits. *error
    // when it fails.
    bool startTask(sol::thread thread, int nargs, std::vector<Task>& tasks, std::string* error);
    // Resumes the tasks born before this update; finished ones are removed. False (and *error)
    // when one fails: at once with stopAtError, otherwise it is logged and dropped.
    bool resumeTasks(std::vector<Task>& tasks, std::string* error, bool stopAtError);
    // Resumes a thread with nargs values on its stack: 1 waiting, 0 finished, -1 failed.
    int resume(lua_State* co, int nargs, std::string* error);
    sol::table makeHandle(entt::entity e);

    const assets::Vfs* vfs_;
    LuaRuntime runtime_;
    HostServices services_;
    scene::Scene* scene_ = nullptr;
    scene::SystemContext* ctx_ = nullptr; // during update
    std::map<entt::entity, Instance> instances_; // entity order: deterministic
    std::vector<Task> tasks_; // owned by no entity
    std::vector<Event> events_;
    std::vector<TriggerHit> triggers_;
    std::vector<TriggerHit> interacts_; // trigger: the interactable; visitor: the actor
    Owner owner_;
    std::uint64_t updates_ = 0;
    sol::protected_function handleFn_; // the API's entity(id)
    std::vector<std::string> brainStates_; // custom brain states the scripts added
};

} // namespace obskur::script
