#include "script/lua_runtime.hpp"

#include "core/log.hpp"

#include <string>

namespace obskur::script {
namespace {

// The count hook runs every kHookEvery instructions in every thread (it is installed on the main
// thread before any other exists, and new threads copy it); while a budget is armed it counts it
// down in the registry slot below.
constexpr int kHookEvery = 1000;
constexpr const char* kBudgetKey = "obskur.budget";

void countHook(lua_State* L, lua_Debug* /*ar*/) {
    lua_getfield(L, LUA_REGISTRYINDEX, kBudgetKey);
    if (!lua_isinteger(L, -1)) { // no call is running under a budget
        lua_pop(L, 1);
        return;
    }
    const lua_Integer left = lua_tointeger(L, -1) - kHookEvery;
    lua_pop(L, 1);
    lua_pushinteger(L, left);
    lua_setfield(L, LUA_REGISTRYINDEX, kBudgetKey);
    if (left <= 0) luaL_error(L, "instruction limit reached");
}

} // namespace

LuaRuntime::LuaRuntime(RuntimeDesc desc) : desc_(desc) {
    lua_.open_libraries(sol::lib::base, sol::lib::string, sol::lib::table, sol::lib::math,
                        sol::lib::utf8, sol::lib::coroutine);
    sol::table g = lua_.globals();
    // No files: dofile and loadfile go; load reads text only, never precompiled bytecode.
    g["dofile"] = sol::lua_nil;
    g["loadfile"] = sol::lua_nil;
    g["string"]["dump"] = sol::lua_nil;
    lua_.script(R"(
        local rawload, select = load, select
        load = function(chunk, name, mode, ...)
            if select("#", ...) > 0 then return rawload(chunk, name, "t", ...) end
            return rawload(chunk, name, "t")
        end
    )");
    g["print"] = [](sol::variadic_args args, sol::this_state s) {
        sol::state_view lua(s);
        const auto tostring = lua["tostring"].get<sol::protected_function>();
        std::string line;
        bool first = true;
        for (const sol::stack_proxy arg : args) {
            if (!first) line += '\t';
            first = false;
            const sol::protected_function_result r = tostring(arg);
            if (r.valid()) line += r.get<std::string>();
        }
        log::info("lua: {}", line);
    };
    if (desc_.instructionLimit != 0)
        lua_sethook(lua_.lua_state(), countHook, LUA_MASKCOUNT, kHookEvery);
    // Seeded random numbers (§3 invariant 5): the same seed gives the same sequence.
    g["math"]["randomseed"](static_cast<lua_Integer>(desc_.seed & 0x7fffffffffffffffull));
}

LuaRuntime::~LuaRuntime() = default;

void LuaRuntime::armBudget() {
    if (desc_.instructionLimit == 0 || budgetDepth_++ > 0) return; // nested: the outer budget
    lua_State* L = lua_.lua_state();
    lua_pushinteger(L, static_cast<lua_Integer>(desc_.instructionLimit));
    lua_setfield(L, LUA_REGISTRYINDEX, kBudgetKey);
}

void LuaRuntime::disarmBudget() {
    if (desc_.instructionLimit == 0 || --budgetDepth_ > 0) return;
    lua_State* L = lua_.lua_state();
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, kBudgetKey);
}

bool LuaRuntime::run(std::string_view code, std::string_view name, std::string* error) {
    const sol::load_result chunk = lua_.load(code, std::string(name), sol::load_mode::text);
    std::string why;
    if (!chunk.valid()) {
        const sol::error e = chunk;
        why = e.what();
    } else {
        const auto fn = chunk.get<sol::protected_function>();
        if (call(fn, &why)) return true;
    }
    log::error("lua: {}", why);
    if (error != nullptr) *error = why;
    return false;
}

sol::environment LuaRuntime::newEnvironment() {
    return sol::environment(lua_, sol::create, lua_.globals());
}

std::optional<sol::table> LuaRuntime::loadIsolated(std::string_view code, std::string_view name,
                                                   std::string* error) {
    const sol::load_result chunk = lua_.load(code, std::string(name), sol::load_mode::text);
    std::string why;
    if (!chunk.valid()) {
        const sol::error e = chunk;
        why = e.what();
    } else {
        const auto fn = chunk.get<sol::protected_function>();
        const sol::environment env = newEnvironment();
        sol::set_environment(env, fn);
        if (call(fn, &why)) return env;
    }
    log::error("lua: {}", why);
    if (error != nullptr) *error = why;
    return std::nullopt;
}

} // namespace obskur::script
