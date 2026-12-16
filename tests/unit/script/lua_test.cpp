#include "core/log.hpp"
#include "script/lua_runtime.hpp"
#include "script/script_host.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using obskur::script::LuaRuntime;
using obskur::script::Script;
using obskur::script::ScriptHost;

namespace {

std::filesystem::path scriptFolder(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "scripts");
    return dir;
}

void writeScript(const std::filesystem::path& dir, const char* name, const char* code) {
    std::ofstream(dir / "scripts" / name, std::ios::binary) << code;
}

std::vector<std::string> events(LuaRuntime& rt) {
    std::vector<std::string> out;
    const sol::table t = rt.lua()["events"];
    for (std::size_t i = 1; i <= t.size(); ++i) out.push_back(t[i].get<std::string>());
    return out;
}

} // namespace

TEST_CASE("the Lua sandbox has no io, os, package, debug or file loading") {
    LuaRuntime rt;
    std::string error;
    const bool sandboxed = rt.run(R"(
        assert(io == nil, "io")
        assert(os == nil, "os")
        assert(package == nil, "package")
        assert(require == nil, "require")
        assert(debug == nil, "debug")
        assert(dofile == nil, "dofile")
        assert(loadfile == nil, "loadfile")
        assert(string.dump == nil, "string.dump")
        assert(collectgarbage ~= nil and string.format ~= nil and table.concat ~= nil)
        assert(utf8.char(72) == "H" and coroutine.wrap ~= nil and math.floor(2.5) == 2)
        -- load takes text; binary chunks are refused
        local f = load("return 1 + 2")
        assert(f() == 3)
        local g, why = load("\27Lua\84\0", "bin")
        assert(g == nil and why:find("binary"), why)
        -- an explicit nil environment still means no environment
        local h = load("return x", "noenv", "t", nil)
        assert(not pcall(h))
        -- the string metatable cannot reach anything dangerous either
        assert(getmetatable("").__index == string)
    )",
                                  "sandbox", &error);
    REQUIRE_MESSAGE(sandboxed, error);
    CHECK_FALSE(rt.run("io.write('x')", "io", &error));
    CHECK(error.find("io") != std::string::npos);
    CHECK_FALSE(rt.run("os.execute('true')", "os"));
    CHECK_FALSE(rt.run("return require('io')", "require"));
}

TEST_CASE("print goes to the log, and errors come back with their place") {
    LuaRuntime rt;
    const std::uint64_t before = obskur::log::lastSeq();
    REQUIRE(rt.run("print('hello', 1 + 2, nil, true)", "print"));
    const auto lines = obskur::log::history(before);
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.back().text == "lua: hello\t3\tnil\ttrue");

    std::string error;
    CHECK_FALSE(rt.run("local x = nil\nreturn x.y", "=oops", &error));
    CHECK(error.find("oops:2") != std::string::npos);
    CHECK_FALSE(rt.run("this is not lua", "=bad", &error));
    CHECK(error.find("bad:1") != std::string::npos);
}

TEST_CASE("math.random is seeded by the runtime") {
    const auto sequence = [](std::uint64_t seed) {
        LuaRuntime rt({.seed = seed});
        std::vector<long long> out;
        for (int i = 0; i < 8; ++i)
            out.push_back(rt.lua()["math"]["random"](1, 1000000).get<long long>());
        return out;
    };
    CHECK(sequence(7) == sequence(7));
    CHECK(sequence(7) != sequence(8));
}

TEST_CASE("a runaway script stops at the instruction limit and the runtime goes on") {
    LuaRuntime rt({.seed = 1, .instructionLimit = 200'000});
    std::string error;
    CHECK_FALSE(rt.run("while true do end", "=spin", &error));
    CHECK(error.find("instruction limit") != std::string::npos);
    CHECK(rt.run("local n = 0 for i = 1, 1000 do n = n + i end assert(n == 500500)", "sum"));
}

TEST_CASE("Script components start, update every step and end, each in its own environment") {
    const auto dir = scriptFolder("scripts_lifecycle");
    writeScript(dir, "counter.lua", R"(
        count = 0
        function on_spawn(self) table.insert(_G.events, "start " .. self.id) end
        function on_update(self, dt)
            count = count + 1
            table.insert(_G.events, string.format("update %d %d %.4f", self.id, count, dt))
        end
        function on_destroy(self) table.insert(_G.events, "destroy " .. self.id) end
    )");
    writeScript(dir, "broken.lua", R"(
        function on_update(self) error("boom") end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    host.runtime().lua()["events"] = host.runtime().lua().create_table();

    auto& reg = scene.registry();
    const entt::entity a = scene.spawn({0.0f, 0.0f, 0.0f});
    const entt::entity b = scene.spawn({0.0f, 0.0f, 0.0f});
    const entt::entity c = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<Script>(b, Script{.path = "scripts/counter.lua"});
    reg.emplace<Script>(a, Script{.path = "scripts/counter.lua"});
    reg.emplace<Script>(c, Script{.path = "scripts/broken.lua"});
    const auto ida = std::to_string(entt::to_integral(a));
    const auto idb = std::to_string(entt::to_integral(b));

    scene.step(0.5f);
    scene.step(0.5f);
    CHECK(events(host.runtime()) ==
          std::vector<std::string>{"start " + ida, "start " + idb, "update " + ida + " 1 0.5000",
                                   "update " + idb + " 1 0.5000", "update " + ida + " 2 0.5000",
                                   "update " + idb + " 2 0.5000"});
    CHECK(host.instanceCount() == 3);
    CHECK(host.failedCount() == 1); // broken.lua failed once and stopped
    // Each instance has its own globals; the shared ones are untouched.
    const sol::table envA = host.environment(a);
    CHECK(envA["count"].get<int>() == 2);
    CHECK_FALSE(host.runtime().lua()["count"].valid());

    host.runtime().lua()["events"] = host.runtime().lua().create_table();
    scene.destroyLater(a); // gone at the end of the step's first phase, before Script
    scene.step(0.5f);
    reg.remove<Script>(b);
    CHECK(events(host.runtime()) == std::vector<std::string>{"destroy " + ida,
                                                             "update " + idb + " 3 0.5000",
                                                             "destroy " + idb});
    CHECK(host.instanceCount() == 1);

    // Detaching ends the rest; the system is gone.
    host.detach();
    CHECK(host.instanceCount() == 0);
    CHECK(scene.systems().names(obskur::scene::Phase::Script).empty());
}

TEST_CASE("a missing script file is reported and does not stop the others") {
    const auto dir = scriptFolder("scripts_missing");
    writeScript(dir, "ok.lua", "function on_update(self) _G.ran = (_G.ran or 0) + 1 end");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    const entt::entity a = scene.spawn({0.0f, 0.0f, 0.0f});
    const entt::entity b = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<Script>(a, Script{.path = "scripts/nope.lua"});
    scene.registry().emplace<Script>(b, Script{.path = "scripts/ok.lua"});
    scene.step(0.1f);
    scene.step(0.1f);
    CHECK(host.failedCount() == 1);
    CHECK(host.runtime().lua()["ran"].get<int>() == 2);
}
