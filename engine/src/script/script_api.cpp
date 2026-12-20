// The engine API scripts see (ARCHITECTURE.md §14, roadmap M10.5). The C++ side is a table of
// plain functions on entity ids; a Lua prelude builds the handles, modules and coroutine helpers
// on top of it, so the hidden table never reaches scripts.

#include "script/script_host.hpp"

#include "core/log.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/state/world_state.hpp"
#include "script/api_ids.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/data/strings.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/inspect.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <variant>

namespace obskur::script {
namespace {

constexpr const char* kPrelude = R"lua(
local host = ...

local Entity = {}
local meta = {}

local function handle(id)
  if id == nil then return nil end
  return setmetatable({ id = id }, meta)
end

local function component(id, name)
  return setmetatable({}, {
    __index = function(_, field) return host.get(id, name, field) end,
    __newindex = function(_, field, value)
      local ok, why = host.set(id, name, field, value)
      if not ok then error(why, 2) end
    end,
  })
end

meta.__index = function(self, key)
  local method = Entity[key]
  if method ~= nil then return method end
  local id = rawget(self, "id")
  if type(key) == "string" and host.has(id, key) then return component(id, key) end
  return nil
end
meta.__eq = function(a, b) return rawget(a, "id") == rawget(b, "id") end
meta.__tostring = function(self) return host.label(rawget(self, "id")) end

function Entity:valid() return host.valid(self.id) end
function Entity:has(name) return host.has(self.id, name) end
function Entity:get(name) return host.get(self.id, name) end
function Entity:set(name, field, value) return host.set(self.id, name, field, value) end
function Entity:name() return host.name(self.id) end
function Entity:position()
  local t = host.get(self.id, "Transform")
  if t == nil then return nil end
  return t.x, t.y, t.z
end
function Entity:set_position(x, y, z) host.place(self.id, x, y, z, false) end
function Entity:teleport(x, y, z) host.place(self.id, x, y, z, true) end
function Entity:destroy() host.destroy(self.id) end
function Entity:remove_for_good() return host.remove_for_good(self.id) end

entity = handle
function spawn(prefab, x, y, z) return handle(host.spawn(prefab, x or 0, y or 0, z or 0)) end
function find(name) return handle(host.find(name)) end

input = { down = host.down, pressed = host.pressed }
world = {
  flag = host.world_flag, set_flag = host.world_set_flag, get = host.world_get,
  set = host.world_set, add = host.world_add, time = host.world_time,
}
audio = { play = host.play }
tr = host.tr
locale = { get = host.locale_get, set = host.locale_set, list = host.locale_list }
scene = { change = host.change, step = host.step, dt = host.dt }
function scene.spawn_point(name)
  local x, y, z = host.spawn_point(name)
  if x == nil then return nil end
  return x, y, z
end
events = { emit = host.emit }
start = host.start

-- Coroutine helpers: each yield waits one fixed step and gets its dt back.
function wait(seconds)
  local t = 0
  while t + 1e-9 < seconds do t = t + coroutine.yield() end
end
function wait_steps(n)
  for _ = 1, n do coroutine.yield() end
end
function wait_until(condition)
  while not condition() do coroutine.yield() end
end
-- Cutscene commands yield on the same fixed clock as other scripts. Skip drains the
-- remaining commands, so story mutations before and after a wait always run.
local function cue(op,e,arg,x,y,z)
  return host.cue(op,e and e.id or -1,arg or "",x or 0,y or 0,z or 0)
end
cutscene = {}
local c = cutscene
function c.play(fn)
  if not cue("begin") then return false end
  local ok,why = pcall(fn)
  cue("end")
  if not ok then error(why) end
  return true
end
function c.timeline(id)
  if not cue("timeline",nil,id) then return false end
  while cue("timeline_active") do coroutine.yield() end
  return cue("timeline_ok")
end
function c.skipping() return cue("skip") end
function c.letterbox(on) cue("letterbox",nil,nil,on and 1 or 0) end
local function tween(seconds,apply)
  local elapsed = 0
  apply(0)
  while elapsed < seconds and not c.skipping() do
    elapsed = elapsed + coroutine.yield()
    if elapsed < seconds then apply(elapsed/seconds) end
  end
  apply(1)
end
function c.wait(seconds) tween(seconds,function() end) end
function c.camera_to(x,y,seconds)
  tween(seconds or 0,function(t) cue("camera",nil,nil,x,y,t) end)
end
function c.camera_follow(e) return cue("follow",e) end
function c.fade_out(s) tween(s,function(t) cue("fade",nil,nil,t) end) end
function c.fade_in(s) tween(s,function(t) cue("fade",nil,nil,1-t) end) end
function c.move(e,x,y,speed)
  if not cue("move",e,nil,x,y,speed or 48) then return false end
  local elapsed=0
  while cue("moving",e) and not c.skipping() and elapsed<60 do
    elapsed=elapsed+coroutine.yield()
  end
  return cue("stop",e)
end
function c.face(e,dir) return cue("face",e,dir) end
function c.anim(e,clip,wait)
  if not cue("anim",e,clip) then return false end
  while wait and not c.skipping() and cue("playing",e) do coroutine.yield() end
  return true
end
function c.say(e,text,seconds)
  cue("say",e,text)
  if seconds then c.wait(seconds)
  elseif not c.skipping() then
    repeat coroutine.yield() until cue("confirm") or c.skipping()
  end
  cue("say",e,"")
end
function c.talk(e,knot)
  if not cue("talk",e,knot) then return false end
  while cue("dialogue") do coroutine.yield() end
  return true
end

function say(text, seconds)
  host.say(text)
  if seconds ~= nil then
    wait(seconds)
  else
    repeat coroutine.yield() until host.pressed("confirm")
  end
  host.say("")
end
-- Walks e's Transform in a straight line at speed world units per second; it arrives on a
-- step, never overshooting.
function move_to(e, x, y, speed)
  speed = speed or 48
  while true do
    local px, py, pz = e:position()
    if px == nil then return end
    local dx, dy = x - px, y - py
    local d = math.sqrt(dx * dx + dy * dy)
    local stride = speed * host.dt()
    if d <= stride then
      e:set_position(x, y, pz)
      return
    end
    e:set_position(px + dx / d * stride, py + dy / d * stride, pz)
    coroutine.yield()
  end
end

-- Brains (M13.3): custom states as tables of enter(self), update(self, dt) -> next state or
-- nil, exit(self); `group` ("calm", "alert", "return", "flee") picks the transitions they share.
brains = {}
function brains.state(name, def)
  host.brain_state(name, def.group or "alert",
    def.enter and function(id) def.enter(handle(id)) end or nil,
    def.update and function(id, dt) return def.update(handle(id), dt) end or nil,
    def.exit and function(id) def.exit(handle(id)) end or nil)
end
function brains.target(e) return handle(host.brain_target(e.id)) end
function brains.state_of(e) return host.brain_state_of(e.id) end
function brains.move_to(e, x, y, z) host.brain_move_to(e.id, x, y, z or 0) end
function brains.stop(e) host.brain_stop(e.id) end
function brains.arrived(e) return host.brain_arrived(e.id) end

-- RPG state: stats, inventory and abilities. Each takes an entity handle (or a raw id) first,
-- and gives nil when the entity lacks the component.
local function idOf(e) if type(e) == "table" then return rawget(e, "id") end return e end
stats = {
  has = function(e, stat) return host.stat_has(idOf(e), stat) end,
  get = function(e, stat) return host.stat_get(idOf(e), stat, "value") end,
  base = function(e, stat) return host.stat_get(idOf(e), stat, "base") end,
  current = function(e, stat) return host.stat_get(idOf(e), stat, "current") end,
  set_base = function(e, stat, v) return host.stat_set(idOf(e), stat, "base", v) end,
  set_current = function(e, stat, v) return host.stat_set(idOf(e), stat, "current", v) end,
  damage = function(e, stat, n) return host.stat_change(idOf(e), stat, -n) end,
  heal = function(e, stat, n) return host.stat_change(idOf(e), stat, n) end,
  level = function(e) return host.stat_level(idOf(e)) end,
  set_level = function(e, n) return host.stat_set_level(idOf(e), n) end,
  -- m: { stat, value, kind = "flat" | "percent" | "multiply", source, duration (seconds) }
  add_modifier = function(e, m)
    return host.stat_add_modifier(idOf(e), m.stat, m.value or 0, m.kind or "flat",
      m.source or "script", m.duration or -1)
  end,
  remove_modifier = function(e, id) return host.stat_remove_modifier(idOf(e), id) end,
  remove_source = function(e, source) return host.stat_remove_source(idOf(e), source) end,
}
inventory = {
  add = function(e, item, n) return host.inv_add(idOf(e), item, n or 1) end,
  fits = function(e, item, n) return host.inv_fits(idOf(e), item, n or 1) end,
  remove = function(e, item, n) return host.inv_remove(idOf(e), item, n or 1) end,
  count = function(e, item) return host.inv_count(idOf(e), item) end,
  has = function(e, item, n) return (host.inv_count(idOf(e), item) or 0) >= (n or 1) end,
  purse = function(e, currency) return host.inv_purse(idOf(e), currency) end,
  items = function(e) return host.inv_items(idOf(e)) end,
  capacity = function(e) return host.inv_capacity(idOf(e)) end,
  use = function(e, item) return host.inv_use(idOf(e), item) end,
}
abilities = {
  use = function(e, id, x, y, z) return host.ability_use(idOf(e), id, x, y, z) end,
  knows = function(e, id) return host.ability_knows(idOf(e), id) end,
  known = function(e) return host.ability_known(idOf(e)) end,
  learn = function(e, id) return host.ability_learn(idOf(e), id, true) end,
  forget = function(e, id) return host.ability_learn(idOf(e), id, false) end,
  cooldown = function(e, id) return host.ability_cooldown(idOf(e), id) end,
  current = function(e) return host.ability_current(idOf(e)) end,
}
quests = {
  start = function(id) return host.quest_start(id) end,
  advance = function(id) return host.quest_advance(id) end,
  set_stage = function(id, stage) return host.quest_set_stage(id, stage) end,
  fail = function(id) return host.quest_fail(id) end,
  complete_objective = function(id, name) return host.quest_objective(id, name) end,
  state = function(id) return host.quest_state(id) end,
  stage = function(id) return host.quest_stage(id) end,
  track = function(id) return host.quest_track(id or "") end,
  tracked = function() return host.quest_tracked() end,
}

return handle
)lua";

sol::object toLua(lua_State* L, const scene::FieldValue& v) {
    switch (v.kind) {
    case scene::FieldValue::Kind::Bool:
        return sol::make_object(L, v.flag);
    case scene::FieldValue::Kind::Number:
        return sol::make_object(L, v.number);
    case scene::FieldValue::Kind::Text:
        return sol::make_object(L, v.text);
    case scene::FieldValue::Kind::List: {
        sol::state_view lua(L);
        sol::table t = lua.create_table(static_cast<int>(v.list.size()), 0);
        for (std::size_t i = 0; i < v.list.size(); ++i) {
            t.raw_set(static_cast<lua_Integer>(i + 1), v.list[i]);
        }
        return t;
    }
    }
    return sol::lua_nil;
}

std::optional<scene::FieldValue> fromLua(const sol::object& o) {
    switch (o.get_type()) {
    case sol::type::boolean:
        return scene::FieldValue::ofBool(o.as<bool>());
    case sol::type::number:
        return scene::FieldValue::ofNumber(o.as<double>());
    case sol::type::string:
        return scene::FieldValue::ofText(o.as<std::string>());
    case sol::type::table: {
        const auto t = o.as<sol::table>();
        std::vector<double> list;
        for (lua_Integer i = 1;; ++i) {
            const sol::object item = t.raw_get<sol::object>(i);
            if (item.get_type() != sol::type::number) break;
            list.push_back(item.as<double>());
        }
        return scene::FieldValue::ofList(std::move(list));
    }
    default:
        return std::nullopt;
    }
}

} // namespace

void ScriptHost::installApi() {
    sol::state& lua = runtime_.lua();
    sol::table host = lua.create_table();

    auto registry = [this]() -> entt::registry* {
        return scene_ != nullptr ? &scene_->registry() : nullptr;
    };

    host.set_function("cue", [this, registry](const std::string& op, lua_Integer id,
                                              const std::string& arg, float x, float y, float z) {
        auto* reg = registry();
        return reg && services_.cue &&
               services_.cue(op, id < 0 ? entt::null : toEntity(*reg, id).value_or(entt::null), arg,
                             x, y, z);
    });
    host.set_function("valid", [registry](lua_Integer id) {
        const entt::registry* reg = registry();
        return reg != nullptr && toEntity(*reg, id).has_value();
    });
    host.set_function("has", [registry](lua_Integer id, const std::string& component) {
        const entt::registry* reg = registry();
        if (reg == nullptr) return false;
        const auto e = toEntity(*reg, id);
        if (!e) return false;
        const entt::meta_type type = scene::findComponent(component);
        if (!type) return false;
        const auto* storage = reg->storage(type.info().hash());
        return storage != nullptr && storage->contains(*e);
    });
    host.set_function(
        "get",
        [this, registry](lua_Integer id, const std::string& component,
                         sol::optional<std::string> field, sol::this_state s) -> sol::object {
            const entt::registry* reg = registry();
            if (reg == nullptr) return sol::lua_nil;
            const auto e = toEntity(*reg, id);
            if (!e) return sol::lua_nil;
            for (const scene::InspectedComponent& c : scene::inspect(*reg, *e, services_.assets)) {
                if (c.type != component) continue;
                if (field) {
                    for (const auto& f : c.fields) {
                        if (f.name == *field) return toLua(s, f.value);
                    }
                    return sol::lua_nil;
                }
                sol::state_view view(s);
                sol::table t = view.create_table();
                for (const auto& f : c.fields) t[f.name] = toLua(s, f.value);
                return t;
            }
            return sol::lua_nil;
        });
    host.set_function(
        "set",
        [this, registry](lua_Integer id, const std::string& component, const std::string& field,
                         const sol::object& value) -> std::tuple<bool, std::string> {
            entt::registry* reg = registry();
            if (reg == nullptr) return {false, "no scene"};
            const auto e = toEntity(*reg, id);
            if (!e) return {false, "entity " + std::to_string(id) + " is gone"};
            const auto v = fromLua(value);
            if (!v || !scene::setField(*reg, *e, component, field, *v,
                                       {.assets = services_.assets, .keep = nullptr})) {
                return {false, "cannot set " + component + "." + field};
            }
            return {true, ""};
        });
    host.set_function(
        "place", [this, registry](lua_Integer id, double x, double y, double z, bool teleport) {
            entt::registry* reg = registry();
            if (reg == nullptr) return;
            const auto e = toEntity(*reg, id);
            if (!e) return;
            const scene::Transform t{
                .x = static_cast<float>(x), .y = static_cast<float>(y), .z = static_cast<float>(z)};
            if (teleport && reg->all_of<physics::Body>(*e)) {
                // A body's position lives in the physics world too (and the camera follows).
                scene_->teleport(*e, {t.x, t.y, t.z});
                return;
            }
            reg->emplace_or_replace<scene::Transform>(*e, t);
            if (teleport) {
                reg->emplace_or_replace<scene::PreviousTransform>(
                    *e, scene::PreviousTransform{.x = t.x, .y = t.y, .z = t.z});
            }
        });
    host.set_function("name", [registry](lua_Integer id) -> sol::optional<std::string> {
        const entt::registry* reg = registry();
        if (reg == nullptr) return sol::nullopt;
        const auto e = toEntity(*reg, id);
        if (!e) return sol::nullopt;
        if (const auto* n = reg->try_get<scene::Name>(*e)) return n->name;
        return sol::nullopt;
    });
    host.set_function("label", [registry](lua_Integer id) {
        const entt::registry* reg = registry();
        if (reg == nullptr) return std::string("entity");
        const auto e = toEntity(*reg, id);
        if (!e) return "#" + std::to_string(id) + " (gone)";
        return scene::entityLabel(*reg, *e);
    });
    host.set_function("destroy", [this, registry](lua_Integer id) {
        entt::registry* reg = registry();
        if (reg == nullptr) return;
        if (const auto e = toEntity(*reg, id)) scene_->destroyLater(*e);
    });
    host.set_function("find", [registry](const std::string& name) -> sol::optional<lua_Integer> {
        const entt::registry* reg = registry();
        if (reg == nullptr) return sol::nullopt;
        std::optional<entt::entity> best;
        for (const auto [e, n] : reg->view<scene::Name>().each()) {
            if (n.name == name && (!best || e < *best)) best = e;
        }
        if (!best) return sol::nullopt;
        return toId(*best);
    });
    host.set_function("spawn",
                      [this](const std::string& path, double x, double y,
                             double z) -> sol::optional<lua_Integer> {
                          if (scene_ == nullptr) return sol::nullopt;
                          const auto text = vfs_->readText(path);
                          if (!text) {
                              log::error("lua: spawn: {} not found", path);
                              return sol::nullopt;
                          }
                          std::string why;
                          const auto prefab = scene::parsePrefab(*text, path, &why);
                          if (!prefab) {
                              log::error("lua: spawn: {}: {}", path, why);
                              return sol::nullopt;
                          }
                          const glm::vec3 pos{static_cast<float>(x), static_cast<float>(y),
                                              static_cast<float>(z)};
                          const entt::entity e = scene::instantiate(
                              *scene_, *prefab, pos, {.assets = services_.assets, .keep = nullptr});
                          auto& reg = scene_->registry();
                          if (!reg.all_of<scene::Name>(e)) {
                              reg.emplace<scene::Name>(
                                  e, scene::Name{std::filesystem::path(path).stem().string()});
                          }
                          return toId(e);
                      });
    // The world state (M11.3).
    host.set_function("world_flag", [this](const std::string& key) {
        return services_.world != nullptr && services_.world->flag(key);
    });
    host.set_function("world_set_flag", [this](const std::string& key, bool on) {
        if (services_.world != nullptr) services_.world->setFlag(key, on);
    });
    host.set_function("world_get",
                      [this](const std::string& key, sol::this_state s) -> sol::object {
                          if (services_.world == nullptr) return sol::lua_nil;
                          const auto v = services_.world->get(key);
                          if (!v) return sol::lua_nil;
                          return std::visit(
                              [&](const auto& x) -> sol::object {
                                  using X = std::decay_t<decltype(x)>;
                                  if constexpr (std::is_same_v<X, std::int64_t>) {
                                      return sol::make_object(s, static_cast<lua_Integer>(x));
                                  } else {
                                      return sol::make_object(s, x);
                                  }
                              },
                              *v);
                      });
    host.set_function("world_set", [this](const std::string& key, const sol::object& value) {
        if (services_.world == nullptr) return;
        switch (value.get_type()) {
        case sol::type::boolean:
            services_.world->set(key, value.as<bool>());
            break;
        case sol::type::string:
            services_.world->set(key, value.as<std::string>());
            break;
        case sol::type::number: {
            lua_State* L = value.lua_state();
            value.push(L);
            const bool integral = lua_isinteger(L, -1) != 0;
            lua_pop(L, 1);
            if (integral) {
                services_.world->set(key, static_cast<std::int64_t>(value.as<lua_Integer>()));
            } else {
                services_.world->set(key, value.as<double>());
            }
            break;
        }
        case sol::type::lua_nil:
            services_.world->erase(key);
            break;
        default:
            throw sol::error("world.set: a value is a boolean, a number or a string");
        }
    });
    host.set_function("world_add", [this](const std::string& key, sol::optional<lua_Integer> by) {
        if (services_.world == nullptr) return lua_Integer{0};
        return static_cast<lua_Integer>(services_.world->add(key, by.value_or(1)));
    });
    host.set_function("world_time", [this]() {
        return services_.world != nullptr ? services_.world->playSeconds() : 0.0;
    });
    host.set_function("remove_for_good", [this, registry](lua_Integer id) {
        entt::registry* reg = registry();
        if (reg == nullptr) return false;
        const auto e = toEntity(*reg, id);
        if (!e) return false;
        if (services_.world == nullptr) {
            scene_->destroyLater(*e);
            return false;
        }
        return services_.world->removeForGood(*scene_, *e);
    });
    // String tables (M11.4): tr(key, {name = value}) and the locale module.
    host.set_function("tr", [](const std::string& key, sol::optional<sol::table> args) {
        const data::Strings* strings = data::activeStrings();
        if (strings == nullptr) return key;
        std::vector<std::pair<std::string, std::string>> named;
        if (args) {
            for (const auto& [k, v] : *args) {
                if (!k.is<std::string>()) continue;
                const sol::state_view state(v.lua_state());
                named.emplace_back(k.as<std::string>(), state["tostring"](v).get<std::string>());
            }
        }
        return strings->tr(key, named);
    });
    host.set_function("locale_get", []() {
        const data::Strings* strings = data::activeStrings();
        return strings != nullptr ? strings->locale() : std::string();
    });
    host.set_function("locale_set", [this](const std::string& locale) {
        return services_.setLocale && services_.setLocale(locale);
    });
    host.set_function("locale_list", [](sol::this_state ts) {
        sol::state_view state(ts);
        sol::table out = state.create_table();
        if (const data::Strings* strings = data::activeStrings()) {
            for (const std::string& l : strings->locales()) out.add(l);
        }
        return out;
    });
    host.set_function("down", [this](const std::string& action) {
        return ctx_ != nullptr && ctx_->input.down(action);
    });
    host.set_function("pressed", [this](const std::string& action) {
        return ctx_ != nullptr && ctx_->input.pressed(action);
    });
    host.set_function("step", [this]() -> lua_Integer {
        return ctx_ != nullptr ? static_cast<lua_Integer>(ctx_->step) : 0;
    });
    host.set_function("dt",
                      [this]() { return ctx_ != nullptr ? static_cast<double>(ctx_->dt) : 0.0; });
    host.set_function("play", [this](const std::string& path) {
        if (services_.playSound) services_.playSound(path);
    });
    host.set_function("change", [this](const std::string& map, sol::optional<std::string> spawn) {
        if (services_.changeScene) services_.changeScene(map, spawn.value_or(""));
    });
    host.set_function("spawn_point", [this](const std::string& name) -> sol::variadic_results {
        sol::variadic_results out;
        sol::state_view state(runtime_.lua());
        const auto at = services_.spawnPoint ? services_.spawnPoint(name) : std::nullopt;
        if (!at) {
            out.push_back(sol::make_object(state, sol::lua_nil));
            return out;
        }
        out.push_back(sol::make_object(state, static_cast<double>(at->x)));
        out.push_back(sol::make_object(state, static_cast<double>(at->y)));
        out.push_back(sol::make_object(state, static_cast<double>(at->z)));
        return out;
    });
    host.set_function("say", [this](const std::string& text) {
        if (services_.say) services_.say(owner_.entity, text);
    });
    host.set_function("emit", [this](const std::string& name, sol::object value) {
        events_.push_back({.name = name, .value = std::move(value)});
    });
    host.set_function("start", [this](sol::protected_function fn, sol::variadic_args args) {
        sol::thread thread = sol::thread::create(runtime_.lua().lua_state());
        lua_State* co = thread.thread_state();
        fn.push(co);
        int n = 0;
        for (const sol::stack_proxy arg : args) {
            sol::stack::push(co, arg.get<sol::object>());
            ++n;
        }
        std::vector<Task>& tasks = owner_.instance != nullptr ? owner_.instance->tasks : tasks_;
        std::string error;
        if (!startTask(std::move(thread), n, tasks, &error)) {
            throw sol::error(error); // fails the caller too
        }
    });

    // Brains (M13.3).
    host.set_function("brain_state", [this](const std::string& name, const std::string& group,
                                            sol::object enter, sol::object update,
                                            sol::object exit) {
        if (services_.brains == nullptr) return;
        rpg::CustomState state;
        if (group == "calm") {
            state.group = rpg::BrainGroup::Calm;
        } else if (group == "return") {
            state.group = rpg::BrainGroup::Return;
        } else if (group == "flee") {
            state.group = rpg::BrainGroup::Flee;
        } else {
            state.group = rpg::BrainGroup::Alert;
        }
        const auto report = [name](const sol::protected_function_result& r) {
            if (r.valid()) return true;
            const sol::error e = r;
            log::error("brain state {}: {}", name, e.what());
            return false;
        };
        const auto id = [](entt::entity e) { return toId(e); };
        if (enter.is<sol::protected_function>()) {
            state.enter = [fn = enter.as<sol::protected_function>(), report,
                           id](rpg::BrainContext& bc) { report(fn(id(bc.entity))); };
        }
        if (update.is<sol::protected_function>()) {
            state.update = [fn = update.as<sol::protected_function>(), report,
                            id](rpg::BrainContext& bc) -> std::optional<std::string> {
                const sol::protected_function_result r = fn(id(bc.entity), bc.ctx.dt);
                if (!report(r) || r.return_count() == 0) return std::nullopt;
                const sol::object next = r.get<sol::object>();
                if (!next.is<std::string>()) return std::nullopt;
                return next.as<std::string>();
            };
        }
        if (exit.is<sol::protected_function>()) {
            state.exit = [fn = exit.as<sol::protected_function>(), report,
                          id](rpg::BrainContext& bc) { report(fn(id(bc.entity))); };
        }
        services_.brains->addState(name, std::move(state));
        if (std::find(brainStates_.begin(), brainStates_.end(), name) == brainStates_.end()) {
            brainStates_.push_back(name);
        }
    });
    host.set_function("brain_target", [registry](lua_Integer id) -> sol::optional<lua_Integer> {
        const entt::registry* reg = registry();
        if (reg == nullptr) return sol::nullopt;
        const auto e = toEntity(*reg, id);
        const auto* p = e ? reg->try_get<rpg::Perception>(*e) : nullptr;
        if (p == nullptr || p->target == entt::null || !reg->valid(p->target)) return sol::nullopt;
        return toId(p->target);
    });
    host.set_function("brain_state_of", [registry](lua_Integer id) -> sol::optional<std::string> {
        const entt::registry* reg = registry();
        if (reg == nullptr) return sol::nullopt;
        const auto e = toEntity(*reg, id);
        const auto* b = e ? reg->try_get<rpg::Brain>(*e) : nullptr;
        if (b == nullptr) return sol::nullopt;
        return b->state;
    });
    host.set_function(
        "brain_move_to", [this, registry](lua_Integer id, double x, double y, double z) {
            entt::registry* reg = registry();
            if (reg == nullptr || services_.brains == nullptr) return;
            const auto e = toEntity(*reg, id);
            auto* b = e ? reg->try_get<rpg::Brain>(*e) : nullptr;
            if (b == nullptr) return;
            services_.brains->moveTo(
                *e, *b, {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)});
        });
    host.set_function("brain_stop", [this, registry](lua_Integer id) {
        entt::registry* reg = registry();
        if (reg == nullptr || services_.brains == nullptr) return;
        const auto e = toEntity(*reg, id);
        if (auto* b = e ? reg->try_get<rpg::Brain>(*e) : nullptr) services_.brains->stop(*e, *b);
    });
    host.set_function("brain_arrived", [this, registry](lua_Integer id) {
        entt::registry* reg = registry();
        if (reg == nullptr || services_.brains == nullptr) return true;
        const auto e = toEntity(*reg, id);
        const auto* b = e ? reg->try_get<rpg::Brain>(*e) : nullptr;
        return b == nullptr || services_.brains->arrived(*e, *b);
    });
    installRpgApi(host);

    const sol::load_result chunk = lua.load(kPrelude, "=obskur", sol::load_mode::text);
    if (!chunk.valid()) {
        const sol::error e = chunk;
        log::error("lua prelude: {}", e.what());
        return;
    }
    const sol::protected_function_result r = chunk.get<sol::protected_function>()(host);
    if (!r.valid()) {
        const sol::error e = r;
        log::error("lua prelude: {}", e.what());
        return;
    }
    handleFn_ = r.get<sol::protected_function>();
}

} // namespace obskur::script
