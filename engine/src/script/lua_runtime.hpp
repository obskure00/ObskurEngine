#pragma once

// The Lua runtime (ARCHITECTURE.md §14, roadmap M10.4): one Lua 5.4 state behind sol2, built
// with OBSKUR_SCRIPTING. Scripts run sandboxed:
//   - only the base, string, table, math, utf8 and coroutine libraries are opened: no io, os,
//     package, require or debug, so a script cannot touch files, processes or the C side;
//   - dofile and loadfile are gone, load takes text only (no precompiled bytecode) and
//     string.dump is removed;
//   - print goes to the engine log;
//   - math.random starts from the runtime's seed, so a run replays the same numbers;
//   - every call into Lua has an instruction budget, so a runaway loop ends in an error
//     instead of a hang.

#include <sol/sol.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace obskur::script {

struct RuntimeDesc {
    std::uint64_t seed = 1; // math.random's seed
    // Lua VM instructions one call may run before it is stopped (0: no limit).
    std::uint64_t instructionLimit = 50'000'000;
};

class LuaRuntime {
public:
    explicit LuaRuntime(RuntimeDesc desc = {});
    ~LuaRuntime();
    LuaRuntime(const LuaRuntime&) = delete;
    LuaRuntime& operator=(const LuaRuntime&) = delete;

    sol::state& lua() { return lua_; }

    // Runs a text chunk in the global environment. False, with the reason in *error (and the
    // log), when it does not compile, fails or runs out of instructions.
    bool run(std::string_view code, std::string_view name, std::string* error = nullptr);

    // Compiles a text chunk with a fresh environment: a table whose missing keys read the
    // globals, so a script's top-level names stay its own. Runs it and returns the environment.
    std::optional<sol::table> loadIsolated(std::string_view code, std::string_view name,
                                           std::string* error = nullptr);

    // Calls fn with the instruction budget; nullopt (and *error) on a Lua error.
    template <class... Args>
    std::optional<sol::object> call(const sol::protected_function& fn, std::string* error,
                                    Args&&... args) {
        armBudget();
        const sol::protected_function_result r = fn(std::forward<Args>(args)...);
        disarmBudget();
        if (!r.valid()) {
            const sol::error e = r;
            if (error != nullptr) *error = e.what();
            return std::nullopt;
        }
        return r.get<sol::object>();
    }

    // A new table whose missing keys read the globals.
    sol::environment newEnvironment();

    // The instruction budget around a call made outside call() (a coroutine resume): arm
    // before, disarm after. Nested calls share the outermost call's budget.
    void armBudget();
    void disarmBudget();

private:
    RuntimeDesc desc_;
    int budgetDepth_ = 0; // nested calls share the outermost call's budget
    sol::state lua_;
};

} // namespace obskur::script
