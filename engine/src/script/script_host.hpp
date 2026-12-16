#pragma once

// Script components and their lifecycle (ARCHITECTURE.md §14, roadmap M10.4). An entity with a
// Script runs a Lua file in its own environment (globals readable, its top-level names its
// own). The file may define
//
//     function on_spawn(self)        -- once, in the first step the entity has the Script
//     function on_update(self, dt)   -- every fixed step (Script phase), after on_spawn
//     function on_destroy(self)      -- when the Script or the entity goes
//
// `self` is a table with the entity's `id`; M10.5 adds the engine bindings to it. Instances run
// in entity order, so a step is deterministic. A script that fails (does not load, errors or
// runs out of instructions) is logged once and stops running until it is reloaded.

#include "script/lua_runtime.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/registry.hpp>

#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace obskur::assets {
class Vfs;
}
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

class ScriptHost {
public:
    // Reads script files through vfs (which must outlive the host).
    explicit ScriptHost(const assets::Vfs& vfs, RuntimeDesc desc = {});
    ~ScriptHost();
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;

    LuaRuntime& runtime() { return runtime_; }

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
    struct Instance {
        std::string path;
        sol::table env;
        sol::table self;
        bool failed = false;
    };
    void update(scene::SystemContext& ctx);
    void onDestroy(entt::registry& registry, entt::entity e);
    void finish(Instance& instance);
    // Calls env[name](self, args...) when it is a function; on an error the instance fails.
    template <class... Args>
    void callHook(Instance& instance, const char* name, Args&&... args);

    const assets::Vfs* vfs_;
    LuaRuntime runtime_;
    scene::Scene* scene_ = nullptr;
    std::map<entt::entity, Instance> instances_; // entity order: deterministic
};

} // namespace obskur::script
