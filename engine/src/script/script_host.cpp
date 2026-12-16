#include "script/script_host.hpp"

#include "core/log.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <vector>

namespace obskur::script {

ScriptHost::ScriptHost(const assets::Vfs& vfs, RuntimeDesc desc) : vfs_(&vfs), runtime_(desc) {
    scene::registerComponent<Script>();
}

ScriptHost::~ScriptHost() {
    detach();
}

void ScriptHost::attach(scene::Scene& scene) {
    if (scene_ == &scene) return;
    detach();
    scene_ = &scene;
    scene.systems().add(scene::Phase::Script, "scripts",
                        [this](scene::SystemContext& ctx) { update(ctx); });
    scene.registry().on_destroy<Script>().connect<&ScriptHost::onDestroy>(*this);
}

void ScriptHost::detach() {
    if (scene_ == nullptr) return;
    for (auto& [e, instance] : instances_) finish(instance);
    instances_.clear();
    scene_->systems().remove("scripts");
    scene_->registry().on_destroy<Script>().disconnect<&ScriptHost::onDestroy>(*this);
    scene_ = nullptr;
}

std::size_t ScriptHost::failedCount() const {
    std::size_t n = 0;
    for (const auto& [e, instance] : instances_) n += instance.failed ? 1 : 0;
    return n;
}

sol::object ScriptHost::environment(entt::entity e) {
    const auto it = instances_.find(e);
    if (it == instances_.end()) return sol::lua_nil;
    return it->second.env;
}

template <class... Args>
void ScriptHost::callHook(Instance& instance, const char* name, Args&&... args) {
    if (instance.failed) return;
    const sol::object hook = instance.env.raw_get<sol::object>(name);
    if (hook.get_type() != sol::type::function) return;
    std::string error;
    if (!runtime_.call(hook.as<sol::protected_function>(), &error, instance.self,
                       std::forward<Args>(args)...)) {
        log::error("{}: {}: {}", instance.path, name, error);
        instance.failed = true;
    }
}

void ScriptHost::finish(Instance& instance) {
    callHook(instance, "on_destroy");
}

void ScriptHost::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    // Scripts that were removed or changed their file: end their instance.
    std::vector<entt::entity> gone;
    for (auto& [e, instance] : instances_) {
        const auto* s = reg.try_get<Script>(e);
        if (s == nullptr || s->path != instance.path) gone.push_back(e);
    }
    for (const entt::entity e : gone) {
        finish(instances_.at(e));
        instances_.erase(e);
    }
    // New scripts start, in entity order.
    std::vector<entt::entity> fresh;
    for (const auto [e, s] : reg.view<Script>().each()) {
        if (s.enabled && !instances_.contains(e)) fresh.push_back(e);
    }
    std::sort(fresh.begin(), fresh.end());
    for (const entt::entity e : fresh) {
        const Script& s = reg.get<Script>(e);
        Instance instance{.path = s.path, .env = {}, .self = {}, .failed = false};
        instance.self = runtime_.lua().create_table();
        instance.self["id"] = static_cast<lua_Integer>(entt::to_integral(e));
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
        callHook(placed, "on_spawn");
    }
    for (auto& [e, instance] : instances_) {
        const auto* s = reg.try_get<Script>(e);
        if (s == nullptr || !s->enabled) continue;
        callHook(instance, "on_update", static_cast<double>(ctx.dt));
    }
}

void ScriptHost::onDestroy(entt::registry& /*registry*/, entt::entity e) {
    const auto it = instances_.find(e);
    if (it == instances_.end()) return;
    finish(it->second);
    instances_.erase(it);
}

} // namespace obskur::script
