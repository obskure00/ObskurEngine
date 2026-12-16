#include "script/script_host.hpp"

#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace obskur::script {

ScriptHost::ScriptHost(const assets::Vfs& vfs, RuntimeDesc desc) : vfs_(&vfs), runtime_(desc) {
    scene::registerComponent<Script>();
    installApi();
}

ScriptHost::~ScriptHost() {
    detach();
    // Custom brain states hold Lua functions of this runtime.
    if (services_.brains != nullptr) {
        for (const std::string& name : brainStates_) services_.brains->removeState(name);
    }
}

void ScriptHost::attach(scene::Scene& scene) {
    if (scene_ == &scene) return;
    detach();
    scene_ = &scene;
    scene.systems().add(scene::Phase::Script, "scripts",
                        [this](scene::SystemContext& ctx) { update(ctx); });
    scene.registry().on_destroy<Script>().connect<&ScriptHost::onDestroy>(*this);
    scene.events().sink<physics::TriggerEnter>().connect<&ScriptHost::onTriggerEnter>(*this);
    scene.events().sink<physics::TriggerExit>().connect<&ScriptHost::onTriggerExit>(*this);
    scene.events().sink<rpg::Interacted>().connect<&ScriptHost::onInteracted>(*this);
}

void ScriptHost::detach() {
    if (scene_ == nullptr) return;
    for (auto& [e, instance] : instances_) finish(e, instance);
    instances_.clear();
    tasks_.clear();
    events_.clear();
    scene_->systems().remove("scripts");
    scene_->registry().on_destroy<Script>().disconnect<&ScriptHost::onDestroy>(*this);
    scene_->events().sink<physics::TriggerEnter>().disconnect<&ScriptHost::onTriggerEnter>(*this);
    scene_->events().sink<physics::TriggerExit>().disconnect<&ScriptHost::onTriggerExit>(*this);
    scene_->events().sink<rpg::Interacted>().disconnect<&ScriptHost::onInteracted>(*this);
    triggers_.clear();
    interacts_.clear();
    scene_ = nullptr;
}

std::size_t ScriptHost::failedCount() const {
    std::size_t n = 0;
    for (const auto& [e, instance] : instances_) n += instance.failed ? 1 : 0;
    return n;
}

std::size_t ScriptHost::taskCount() const {
    std::size_t n = tasks_.size();
    for (const auto& [e, instance] : instances_) n += instance.tasks.size();
    return n;
}

sol::object ScriptHost::environment(entt::entity e) {
    const auto it = instances_.find(e);
    if (it == instances_.end()) return sol::lua_nil;
    return it->second.env;
}

void ScriptHost::emit(std::string_view name, std::string_view value) {
    events_.push_back(
        {.name = std::string(name), .value = sol::make_object(runtime_.lua(), std::string(value))});
}

int ScriptHost::resume(lua_State* co, int nargs, std::string* error) {
    lua_State* main = runtime_.lua().lua_state();
    int results = 0;
    runtime_.armBudget();
    const int status = lua_resume(co, main, nargs, &results);
    runtime_.disarmBudget();
    if (status == LUA_YIELD) {
        lua_pop(co, results);
        return 1;
    }
    if (status == LUA_OK) {
        lua_pop(co, results);
        return 0;
    }
    if (error != nullptr) {
        const char* message = lua_tostring(co, -1);
        *error = message != nullptr ? message : "error";
    }
    lua_settop(co, 0);
    return -1;
}

bool ScriptHost::startTask(sol::thread thread, int nargs, std::vector<Task>& tasks,
                           std::string* error) {
    const int r = resume(thread.thread_state(), nargs, error);
    if (r == 1) tasks.push_back({.thread = std::move(thread), .born = updates_});
    return r >= 0;
}

bool ScriptHost::resumeTasks(std::vector<Task>& tasks, std::string* error, bool stopAtError) {
    bool failed = false;
    const double dt = ctx_ != nullptr ? static_cast<double>(ctx_->dt) : 0.0;
    // By index: tasks started while resuming are appended (and wait for the next update).
    const std::size_t n = tasks.size();
    std::vector<bool> done(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        if (tasks[i].born >= updates_) continue;
        lua_State* co = tasks[i].thread.thread_state();
        lua_pushnumber(co, dt);
        const int r = resume(co, 1, error);
        if (r < 0) {
            failed = true;
            if (stopAtError) return false;
            log::error("lua: {}", *error);
        }
        done[i] = r <= 0;
    }
    std::vector<Task> kept;
    kept.reserve(tasks.size());
    for (std::size_t i = 0; i < tasks.size(); ++i) {
        if (i >= n || !done[i]) kept.push_back(std::move(tasks[i]));
    }
    tasks.swap(kept);
    return !failed;
}

template <class... Args>
bool ScriptHost::callHook(entt::entity e, Instance& instance, const char* name, Args&&... args) {
    if (instance.failed) return false;
    const sol::object hook = instance.env.raw_get<sol::object>(name);
    if (hook.get_type() != sol::type::function) return true;
    sol::thread thread = sol::thread::create(runtime_.lua().lua_state());
    lua_State* co = thread.thread_state();
    hook.push(co);
    instance.self.push(co);
    (sol::stack::push(co, std::forward<Args>(args)), ...);
    const Owner saved = owner_;
    owner_ = {.instance = &instance, .entity = e};
    std::string error;
    const bool ok =
        startTask(std::move(thread), 1 + static_cast<int>(sizeof...(Args)), instance.tasks, &error);
    owner_ = saved;
    if (!ok) {
        log::error("{}: {}: {}", instance.path, name, error);
        instance.failed = true;
        instance.tasks.clear();
    }
    return ok;
}

bool ScriptHost::startChunk(std::string_view code, std::string_view name, std::string* error) {
    sol::state& lua = runtime_.lua();
    const sol::load_result chunk = lua.load(code, std::string(name), sol::load_mode::text);
    std::string why;
    if (!chunk.valid()) {
        const sol::error e = chunk;
        why = e.what();
    } else {
        const auto fn = chunk.get<sol::protected_function>();
        sol::thread thread = sol::thread::create(lua.lua_state());
        fn.push(thread.thread_state());
        const Owner saved = owner_;
        owner_ = {};
        const bool ok = startTask(std::move(thread), 0, tasks_, &why);
        owner_ = saved;
        if (ok) return true;
    }
    log::error("lua: {}", why);
    if (error != nullptr) *error = why;
    return false;
}

void ScriptHost::finish(entt::entity e, Instance& instance) {
    callHook(e, instance, "on_destroy");
    instance.tasks.clear();
}

sol::table ScriptHost::makeHandle(entt::entity e) {
    const sol::protected_function_result r =
        handleFn_(static_cast<lua_Integer>(entt::to_integral(e)));
    return r.get<sol::table>();
}

void ScriptHost::update(scene::SystemContext& ctx) {
    ctx_ = &ctx;
    ++updates_;
    auto& reg = ctx.registry;
    // Scripts that were removed or changed their file: end their instance.
    std::vector<entt::entity> gone;
    for (auto& [e, instance] : instances_) {
        const auto* s = reg.try_get<Script>(e);
        if (s == nullptr || s->path != instance.path) gone.push_back(e);
    }
    for (const entt::entity e : gone) {
        finish(e, instances_.at(e));
        instances_.erase(e);
    }
    // Events emitted before this step, to every instance in entity order.
    std::vector<Event> events;
    events.swap(events_);
    for (const Event& event : events) {
        for (auto& [e, instance] : instances_) {
            callHook(e, instance, "on_event", event.name, event.value);
        }
    }
    // Trigger hits of the previous step, in the order the scene reported them.
    std::vector<TriggerHit> hits;
    hits.swap(triggers_);
    for (const TriggerHit& hit : hits) {
        const auto it = instances_.find(hit.trigger);
        if (it == instances_.end()) continue;
        const sol::table other =
            reg.valid(hit.visitor) ? makeHandle(hit.visitor) : runtime_.lua().create_table();
        callHook(hit.trigger, it->second, hit.enter ? "on_trigger_enter" : "on_trigger_exit",
                 other);
    }
    // Interactions of the previous step (M12.3), in the order they were sent.
    hits.clear();
    hits.swap(interacts_);
    for (const TriggerHit& hit : hits) {
        const auto it = instances_.find(hit.trigger);
        if (it == instances_.end()) continue;
        const sol::table actor =
            reg.valid(hit.visitor) ? makeHandle(hit.visitor) : runtime_.lua().create_table();
        callHook(hit.trigger, it->second, "on_interact", actor);
    }
    // New scripts start, in entity order.
    std::vector<entt::entity> fresh;
    for (const auto [e, s] : reg.view<Script>().each()) {
        if (s.enabled && !instances_.contains(e)) fresh.push_back(e);
    }
    std::sort(fresh.begin(), fresh.end());
    for (const entt::entity e : fresh) {
        const Script& s = reg.get<Script>(e);
        Instance instance{.path = s.path, .env = {}, .self = makeHandle(e), .tasks = {}};
        instance.modified = vfs_->modifiedTime(s.path).value_or(-1);
        const auto code = vfs_->readText(s.path);
        std::string error;
        if (!code) {
            log::error("{}: script not found", s.path);
            instance.failed = true;
        } else if (auto env = runtime_.loadIsolated(*code, "@" + s.path, &error)) {
            instance.env = std::move(*env);
        } else {
            instance.failed = true;
        }
        auto& placed = instances_.emplace(e, std::move(instance)).first->second;
        callHook(e, placed, "on_spawn");
    }
    // Coroutines owned by no entity, then each instance's waiting coroutines and on_update.
    std::string error;
    resumeTasks(tasks_, &error, false); // a failing one is logged and dropped
    for (auto& [e, instance] : instances_) {
        const auto* s = reg.try_get<Script>(e);
        if (s == nullptr || !s->enabled || instance.failed) continue;
        const Owner saved = owner_;
        owner_ = {.instance = &instance, .entity = e};
        const bool ok = resumeTasks(instance.tasks, &error, true);
        owner_ = saved;
        if (!ok) {
            log::error("{}: {}", instance.path, error);
            instance.failed = true;
            instance.tasks.clear();
            continue;
        }
        callHook(e, instance, "on_update", static_cast<double>(ctx.dt));
    }
    ctx_ = nullptr;
}

std::size_t ScriptHost::reloadChanged() {
    std::vector<entt::entity> changed;
    for (const auto& [e, instance] : instances_) {
        const std::int64_t t = vfs_->modifiedTime(instance.path).value_or(-1);
        if (t != instance.modified) changed.push_back(e);
    }
    std::size_t n = 0;
    for (const entt::entity e : changed) n += reload(e) ? 1 : 0;
    return n;
}

bool ScriptHost::reload(entt::entity e) {
    const auto it = instances_.find(e);
    if (it == instances_.end()) return false;
    Instance& instance = it->second;
    instance.modified = vfs_->modifiedTime(instance.path).value_or(-1);
    const auto code = vfs_->readText(instance.path);
    if (!code) {
        log::error("{}: script not found", instance.path);
        return false;
    }
    sol::state& lua = runtime_.lua();
    const sol::load_result chunk = lua.load(*code, "@" + instance.path, sol::load_mode::text);
    std::string error;
    if (!chunk.valid()) {
        const sol::error err = chunk;
        log::error("{}: reload: {}", instance.path, err.what());
        return false;
    }
    const auto fn = chunk.get<sol::protected_function>();
    const bool fresh = instance.failed || !instance.env.valid();
    if (fresh) {
        instance.env = runtime_.newEnvironment();
        instance.tasks.clear();
    }
    {
        // The chunk's _ENV (its first upvalue) becomes the instance's environment.
        lua_State* L = lua.lua_state();
        fn.push(L);
        instance.env.push(L);
        lua_setupvalue(L, -2, 1);
        lua_pop(L, 1);
    }
    const Owner saved = owner_;
    owner_ = {.instance = &instance, .entity = e};
    const bool ok = runtime_.call(fn, &error).has_value();
    owner_ = saved;
    if (!ok) {
        log::error("{}: reload: {}", instance.path, error);
        if (fresh) instance.failed = true;
        return false;
    }
    instance.failed = false;
    log::info("{}: reloaded", instance.path);
    callHook(e, instance, fresh ? "on_spawn" : "on_reload");
    return true;
}

bool ScriptHost::repl(std::string_view line, std::string* output) {
    sol::state& lua = runtime_.lua();
    // An expression first ("1 + 2", "find('hero')"), then a statement.
    sol::load_result chunk =
        lua.load("return " + std::string(line), "=console", sol::load_mode::text);
    if (!chunk.valid()) chunk = lua.load(line, "=console", sol::load_mode::text);
    if (!chunk.valid()) {
        const sol::error err = chunk;
        if (output != nullptr) *output = err.what();
        return false;
    }
    sol::thread thread = sol::thread::create(lua.lua_state());
    lua_State* co = thread.thread_state();
    chunk.get<sol::protected_function>().push(co);
    const Owner saved = owner_;
    owner_ = {};
    lua_State* main = lua.lua_state();
    int results = 0;
    runtime_.armBudget();
    const int status = lua_resume(co, main, 0, &results);
    runtime_.disarmBudget();
    owner_ = saved;
    if (status == LUA_YIELD) {
        lua_pop(co, results);
        tasks_.push_back({.thread = std::move(thread), .born = updates_});
        if (output != nullptr) *output = "(waiting)";
        return true;
    }
    if (status != LUA_OK) {
        const char* message = lua_tostring(co, -1);
        if (output != nullptr) *output = message != nullptr ? message : "error";
        lua_settop(co, 0);
        return false;
    }
    std::string text;
    const int base = lua_gettop(co) - results;
    for (int i = 1; i <= results; ++i) {
        text += i == 1 ? "= " : ", ";
        text += luaL_tolstring(co, base + i, nullptr); // pushes the string
        lua_pop(co, 1);
    }
    lua_settop(co, 0);
    if (output != nullptr) *output = text;
    return true;
}

void ScriptHost::onTriggerEnter(const physics::TriggerEnter& hit) {
    triggers_.push_back({.enter = true,
                         .trigger = static_cast<entt::entity>(hit.trigger),
                         .visitor = static_cast<entt::entity>(hit.visitor)});
}

void ScriptHost::onTriggerExit(const physics::TriggerExit& hit) {
    triggers_.push_back({.enter = false,
                         .trigger = static_cast<entt::entity>(hit.trigger),
                         .visitor = static_cast<entt::entity>(hit.visitor)});
}

void ScriptHost::onInteracted(const rpg::Interacted& hit) {
    interacts_.push_back({.enter = true, .trigger = hit.target, .visitor = hit.actor});
}

void ScriptHost::onDestroy(entt::registry& /*registry*/, entt::entity e) {
    const auto it = instances_.find(e);
    if (it == instances_.end()) return;
    finish(e, it->second);
    instances_.erase(it);
}

} // namespace obskur::script
