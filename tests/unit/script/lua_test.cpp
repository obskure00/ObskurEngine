#include "core/log.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/state/world_state.hpp"
#include "rpg/stats/stats.hpp"
#include "script/lua_runtime.hpp"
#include "script/script_host.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/data/strings.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <chrono>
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
    const sol::table t = rt.lua()["trace"];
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
        function on_spawn(self) table.insert(_G.trace, "start " .. self.id) end
        function on_update(self, dt)
            count = count + 1
            table.insert(_G.trace, string.format("update %d %d %.4f", self.id, count, dt))
        end
        function on_destroy(self) table.insert(_G.trace, "destroy " .. self.id) end
    )");
    writeScript(dir, "broken.lua", R"(
        function on_update(self) error("boom") end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    host.runtime().lua()["trace"] = host.runtime().lua().create_table();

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

    host.runtime().lua()["trace"] = host.runtime().lua().create_table();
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

TEST_CASE("entity handles reach components through meta, spawn prefabs and find by name") {
    const auto dir = scriptFolder("scripts_handles");
    std::filesystem::create_directories(dir / "prefabs");
    std::ofstream(dir / "prefabs" / "crate.json", std::ios::binary)
        << R"({"components": {"Sprite": {"pivot": [16, 30], "tint": "#80ff0000"}}})";
    writeScript(dir, "director.lua", R"(
        function on_spawn(self)
            local crate = spawn("prefabs/crate.json", 10, 20, 0)
            assert(crate ~= nil and crate:valid() and crate:name() == "crate")
            assert(find("crate") == crate)
            assert(crate:has("Sprite") and not crate:has("Light"))
            assert(crate.Light == nil and crate.Nonsense == nil)
            local pivot = crate.Sprite.pivot
            assert(pivot[1] == 16 and pivot[2] == 30)
            crate.Sprite.pivot = {8, 12}
            assert(crate:get("Sprite").pivot[2] == 12)
            assert(crate.Transform.x == 10 and crate.Transform.y == 20)
            crate.Transform.x = 11
            local ok = pcall(function() crate.Sprite.nonsense = 1 end)
            assert(not ok)
            self.crate = crate -- handles are tables: scripts keep state on them
            _G.trace = tostring(crate)
        end
        function on_update(self)
            if scene.step() == 0 then return end
            if self.crate:valid() then self.crate:destroy() else gone = true end
        end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    const entt::entity director = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<Script>(director, Script{.path = "scripts/director.lua"});

    scene.step(0.1f);
    REQUIRE(host.failedCount() == 0);
    const sol::table env = host.environment(director);
    entt::entity crate = entt::null;
    for (const auto [e, n] : scene.registry().view<obskur::scene::Name>().each()) {
        if (n.name == "crate") crate = e;
    }
    REQUIRE(crate != entt::null);
    CHECK(scene.registry().get<obskur::scene::Transform>(crate).x == doctest::Approx(11.0));
    CHECK(scene.registry().get<obskur::scene::Sprite>(crate).pivot == glm::ivec2(8, 12));
    CHECK(host.runtime().lua()["trace"].get<std::string>().find("crate") != std::string::npos);
    scene.step(0.1f); // on_update destroys the crate
    scene.step(0.1f);
    CHECK_FALSE(scene.registry().valid(crate));
    CHECK(env["gone"].get<bool>());
}

TEST_CASE("callbacks wait as coroutines, resumed once per step, in a fixed order") {
    const auto dir = scriptFolder("scripts_coroutines");
    writeScript(dir, "cutscene.lua", R"(
        function on_spawn(self)
            table.insert(_G.trace, "spawn " .. scene.step())
            wait(0.5)            -- two steps of 0.25
            table.insert(_G.trace, "waited " .. scene.step())
            say("Hello there", 0.25)
            table.insert(_G.trace, "said " .. scene.step())
            move_to(self, 10, 0, 20) -- 5 units per step: two steps
            table.insert(_G.trace, "moved " .. scene.step())
            events.emit("cutscene_done", 7)
        end
        function on_update(self, dt)
            if scene.step() == 1 then
                start(function(n)
                    wait_steps(n)
                    table.insert(_G.trace, "side " .. scene.step())
                end, 2)
            end
        end
    )");
    writeScript(dir, "listener.lua", R"(
        function on_event(self, name, value)
            table.insert(_G.trace, "event " .. name .. " " .. tostring(value) .. " " .. scene.step())
        end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));

    // Runs the same cutscene twice from scratch: the traces must match.
    std::vector<std::vector<std::string>> runs;
    for (int run = 0; run < 2; ++run) {
        obskur::scene::Scene scene;
        ScriptHost host(vfs);
        std::vector<std::string> lines;
        host.setServices({.assets = nullptr,
                          .playSound = {},
                          .changeScene = {},
                          .say =
                              [&](entt::entity who, std::string_view text) {
                                  lines.push_back(std::to_string(entt::to_integral(who)) + ":" +
                                                  std::string(text));
                              },
                          .setLocale = {},
                          .spawnPoint = {}});
        host.attach(scene);
        host.runtime().lua()["trace"] = host.runtime().lua().create_table();
        const entt::entity actor = scene.spawn({0.0f, 0.0f, 0.0f});
        const entt::entity listener = scene.spawn({0.0f, 0.0f, 0.0f});
        scene.registry().emplace<Script>(actor, Script{.path = "scripts/cutscene.lua"});
        scene.registry().emplace<Script>(listener, Script{.path = "scripts/listener.lua"});
        for (int i = 0; i < 10; ++i) scene.step(0.25f);
        CHECK(host.failedCount() == 0);
        CHECK(host.taskCount() == 0);
        CHECK(scene.registry().get<obskur::scene::Transform>(actor).x == doctest::Approx(10.0));
        const auto id = std::to_string(entt::to_integral(actor));
        CHECK(lines == std::vector<std::string>{id + ":Hello there", id + ":"});
        auto trace = events(host.runtime());
        trace.push_back("lines " + std::to_string(lines.size()));
        runs.push_back(trace);
    }
    CHECK(runs[0] == std::vector<std::string>{"spawn 0", "waited 2", "said 3", "side 3", "moved 4",
                                              "event cutscene_done 7 5", "lines 2"});
    CHECK(runs[0] == runs[1]);
}

TEST_CASE("a chunk can run as a cutscene owned by no entity; an error inside a wait is logged") {
    const auto dir = scriptFolder("scripts_chunk");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    auto& lua = host.runtime().lua();
    CHECK(host.startChunk("n = 0 while n < 3 do n = n + 1 wait_steps(1) end", "=cutscene"));
    CHECK(host.taskCount() == 1);
    CHECK(lua["n"].get<int>() == 1);
    scene.step(0.1f);
    scene.step(0.1f);
    CHECK(lua["n"].get<int>() == 3);
    scene.step(0.1f);
    CHECK(host.taskCount() == 0);

    std::string error;
    CHECK_FALSE(host.startChunk("this is not lua", "=bad", &error));
    CHECK(host.startChunk("wait_steps(1) error('late')", "=late"));
    obskur::log::clearHistory();
    scene.step(0.1f);
    CHECK(host.taskCount() == 0);
    bool logged = false;
    for (const auto& entry : obskur::log::history()) {
        logged = logged || entry.text.find("late") != std::string::npos;
    }
    CHECK(logged);
}

TEST_CASE("editing a script reloads it in place: state stays, new functions take over") {
    const auto dir = scriptFolder("scripts_reload");
    writeScript(dir, "door.lua", R"(
        opened = opened or 0
        message = "creak"
        function on_update(self) opened = opened + 1 end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    const entt::entity door = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<Script>(door, Script{.path = "scripts/door.lua"});
    scene.step(0.1f);
    scene.step(0.1f);
    CHECK(host.reloadChanged() == 0); // nothing changed
    const sol::table env = host.environment(door);
    CHECK(env["opened"].get<int>() == 2);

    // A new version: a bigger step, a new message, and on_reload.
    writeScript(dir, "door.lua", R"(
        opened = opened or 0
        message = "swings open"
        function on_update(self) opened = opened + 10 end
        function on_reload(self) reloads = (reloads or 0) + 1 end
    )");
    std::filesystem::last_write_time(
        dir / "scripts" / "door.lua",
        std::filesystem::last_write_time(dir / "scripts" / "door.lua") + std::chrono::seconds(2));
    CHECK(host.reloadChanged() == 1);
    CHECK(env["opened"].get<int>() == 2); // kept
    CHECK(env["message"].get<std::string>() == "swings open");
    CHECK(env["reloads"].get<int>() == 1);
    scene.step(0.1f);
    CHECK(env["opened"].get<int>() == 12);

    // A broken edit keeps the running version.
    writeScript(dir, "door.lua", "function on_update(self) opened = opened + ");
    std::filesystem::last_write_time(
        dir / "scripts" / "door.lua",
        std::filesystem::last_write_time(dir / "scripts" / "door.lua") + std::chrono::seconds(4));
    CHECK(host.reloadChanged() == 0);
    scene.step(0.1f);
    CHECK(env["opened"].get<int>() == 22);
    CHECK(host.failedCount() == 0);
}

TEST_CASE("the console's Lua line prints expressions, runs statements and may wait") {
    const auto dir = scriptFolder("scripts_repl");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.attach(scene);
    std::string out;
    CHECK(host.repl("1 + 2", &out));
    CHECK(out == "= 3");
    CHECK(host.repl("x = 5", &out));
    CHECK(out.empty());
    CHECK(host.repl("x, 'a', nil", &out));
    CHECK(out == "= 5, a, nil");
    CHECK_FALSE(host.repl("x +", &out));
    CHECK(out.find("console") != std::string::npos);
    CHECK_FALSE(host.repl("error('no')", &out));
    CHECK(out.find("no") != std::string::npos);
    CHECK(host.repl("wait_steps(1) x = 6", &out));
    CHECK(out == "(waiting)");
    scene.step(0.1f);
    CHECK(host.runtime().lua()["x"].get<int>() == 6);
    CHECK_FALSE(host.repl("io.open('x')", &out)); // still sandboxed
}

TEST_CASE("a door script hears bodies entering and leaving its trigger") {
    const auto dir = scriptFolder("scripts_trigger");
    writeScript(dir, "door.lua", R"(
        function on_trigger_enter(self, other)
            table.insert(_G.trace, "enter " .. other:name() .. " " .. scene.step())
        end
        function on_trigger_exit(self, other)
            table.insert(_G.trace, "exit " .. other:name() .. " " .. scene.step())
        end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    scene.setMap(obskur::world::TileMap({.size = {8, 8}}));
    ScriptHost host(vfs);
    host.attach(scene);
    host.runtime().lua()["trace"] = host.runtime().lua().create_table();
    auto& reg = scene.registry();
    const entt::entity door = scene.spawn({64.0f, 32.0f, 0.0f});
    reg.emplace<obskur::physics::Trigger>(door,
                                          obskur::physics::Trigger{.bottom = 0.0f, .top = 4.0f});
    reg.emplace<Script>(door, Script{.path = "scripts/door.lua"});
    const entt::entity hero = scene.spawn({32.0f, 32.0f, 0.0f});
    reg.emplace<obskur::physics::Body>(hero, obskur::physics::Body{.velocity = {60.0f, 0.0f}});
    reg.emplace<obskur::scene::Name>(hero, obskur::scene::Name{"hero"});
    for (int i = 0; i < 60; ++i) scene.step(1.0f / 60.0f);
    const auto trace = events(host.runtime());
    REQUIRE(trace.size() == 2);
    CHECK(trace[0].starts_with("enter hero "));
    CHECK(trace[1].starts_with("exit hero "));
    CHECK(host.failedCount() == 0);
}

TEST_CASE("Lua reads and writes the world state") {
    const auto dir = scriptFolder("scripts_world");
    writeScript(dir, "lever.lua", R"(
        function on_spawn(self)
            if not world.flag("gate.open") then world.set_flag("gate.open", true) end
            world.set("gate.pulls", world.add("lever.pulls"))
            world.set("gate.label", "north")
            world.set("gate.weight", 2.5)
            _G.seen = { world.get("gate.pulls"), world.get("gate.label"), world.get("gate.weight"),
                        world.get("nothing") }
            self:remove_for_good()
        end
    )");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::scene::Scene scene;
    obskur::rpg::WorldState world;
    ScriptHost host(vfs);
    host.setServices({.assets = nullptr,
                      .playSound = {},
                      .changeScene = {},
                      .world = &world,
                      .say = {},
                      .setLocale = {},
                      .spawnPoint = {}});
    host.attach(scene);
    const entt::entity lever = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<obskur::scene::PersistentId>(lever, obskur::scene::PersistentId{9, 2});
    scene.registry().emplace<Script>(lever, Script{.path = "scripts/lever.lua"});
    scene.step(0.1f);
    CHECK(host.failedCount() == 0);
    CHECK(world.flag("gate.open"));
    CHECK(world.integer("lever.pulls") == 1);
    CHECK(world.integer("gate.pulls") == 1);
    CHECK(world.text("gate.label") == "north");
    CHECK(world.number("gate.weight") == doctest::Approx(2.5));
    const sol::table seen = host.runtime().lua()["seen"];
    CHECK(seen[1].get<int>() == 1);
    CHECK(seen[2].get<std::string>() == "north");
    CHECK(seen[3].get<double>() == doctest::Approx(2.5));
    CHECK_FALSE(scene.registry().valid(lever));
    REQUIRE(world.delta(9) != nullptr);
    CHECK(world.delta(9)->removed.contains(2));
}

TEST_CASE("Lua reads string tables and switches the locale") {
    const auto dir = scriptFolder("scripts_strings");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::data::Strings strings;
    strings.addCsv("key,en,de\nhello,\"Hello, {name}!\",\"Hallo, {name}!\"\n", "strings/a.csv");
    obskur::data::setActiveStrings(&strings);
    obskur::scene::Scene scene;
    ScriptHost host(vfs);
    host.setServices({.assets = nullptr,
                      .playSound = {},
                      .changeScene = {},
                      .world = nullptr,
                      .say = {},
                      .setLocale = [&](std::string_view l) { return strings.setLocale(l); },
                      .spawnPoint = {}});
    host.attach(scene);
    std::string out;
    CHECK(host.repl("tr('hello', {name = 'Mira'})", &out));
    CHECK(out == "= Hello, Mira!");
    CHECK(host.repl("locale.get(), #locale.list()", &out));
    CHECK(out == "= en, 2");
    CHECK(host.repl("locale.set('fr')", &out));
    CHECK(out == "= false");
    CHECK(host.repl("locale.set('de')", &out));
    CHECK(out == "= true");
    CHECK(host.repl("tr('hello', {name = 3})", &out));
    CHECK(out == "= Hallo, 3!");
    CHECK(host.repl("tr('nope')", &out));
    CHECK(out == "= nope");
    obskur::data::setActiveStrings(nullptr);
}

TEST_CASE("Lua adds custom brain states, and they go with the host") {
    obskur::assets::Vfs vfs;
    obskur::scene::Scene scene;
    obskur::world::TileMap map(obskur::world::TileMapDesc{.size = {12, 12}});
    scene.setMap(map);
    auto grid = std::make_shared<const obskur::rpg::NavGrid>(
        obskur::rpg::NavGrid::build(map, {}, obskur::rpg::NavAgent{}));
    obskur::rpg::BrainDef def;
    def.id = "dancer";
    def.calm = "sway";
    auto lib = obskur::rpg::BrainLibrary::build(std::vector<obskur::rpg::BrainDef>{def});
    REQUIRE(lib);
    obskur::rpg::BrainSystem brains(
        scene, std::make_shared<const obskur::rpg::BrainLibrary>(std::move(*lib)), grid);
    obskur::rpg::addSteering(scene);

    const entt::entity e = scene.spawn({40.0f, 40.0f, 0.0f});
    scene.registry().emplace<obskur::physics::Body>(e);
    scene.registry().emplace<obskur::rpg::Brain>(e).def = "dancer";
    {
        ScriptHost host(vfs);
        obskur::script::HostServices services;
        services.brains = &brains;
        host.setServices(services);
        host.attach(scene);
        host.runtime().lua()["trace"] = host.runtime().lua().create_table();
        REQUIRE(host.startChunk(R"(
            brains.state("sway", {
                group = "calm",
                enter = function(self) table.insert(trace, "enter " .. brains.state_of(self)) end,
                update = function(self, dt)
                    if brains.arrived(self) then
                        local x, y = self:position()
                        if x > 100 then return "idle" end
                        brains.move_to(self, 136, 40)
                    end
                end,
                exit = function(self) table.insert(trace, "exit") end,
            })
        )",
                                "brain states"));
        CHECK(brains.hasState("sway"));
        for (int i = 0; i < 400 && scene.registry().get<obskur::rpg::Brain>(e).state != "idle";
             ++i) {
            scene.step(1.0f / 60.0f);
        }
        CHECK(scene.registry().get<obskur::rpg::Brain>(e).state == "idle");
        CHECK(scene.registry().get<obskur::scene::Transform>(e).x > 100.0f);
        CHECK(events(host.runtime()) == std::vector<std::string>{"enter sway", "exit"});
    }
    CHECK_FALSE(brains.hasState("sway"));
}

TEST_CASE("Lua reads and changes stats, inventories and abilities") {
    namespace rpg = obskur::rpg;
    obskur::assets::Vfs vfs;
    obskur::scene::Scene scene;
    obskur::world::TileMap map(obskur::world::TileMapDesc{.size = {12, 12}});
    scene.setMap(map);

    std::vector<rpg::StatDef> statDefs(2);
    statDefs[0].id = "hp";
    statDefs[0].value = 100.0;
    statDefs[0].resource = true;
    statDefs[1].id = "mp";
    statDefs[1].value = 20.0;
    statDefs[1].resource = true;
    auto sheet = std::make_shared<const rpg::StatSheet>(*rpg::StatSheet::build(statDefs));

    std::vector<rpg::ItemDef> itemDefs(2);
    itemDefs[0].id = "potion";
    itemDefs[0].stackSize = 5;
    itemDefs[0].category = "consumable";
    itemDefs[0].use = "heal hp 30; event drank";
    itemDefs[1].id = "gold";
    itemDefs[1].stackSize = 99;
    itemDefs[1].category = "currency";
    std::vector<std::string> errors;
    auto items = rpg::ItemLibrary::build(itemDefs, {}, sheet.get(), nullptr, &errors);
    REQUIRE_MESSAGE(items, (errors.empty() ? std::string() : errors.front()));

    std::vector<rpg::AbilityDef> abilityDefs(2);
    abilityDefs[0].id = "roll";
    abilityDefs[0].effects = "dash";
    abilityDefs[0].cooldown = 0.5;
    abilityDefs[1].id = "focus";
    abilityDefs[1].effects = "dash";
    abilityDefs[1].cost = "mp 50";
    auto abilityLib = rpg::AbilityLibrary::build(abilityDefs, {}, &errors);
    REQUIRE_MESSAGE(abilityLib, (errors.empty() ? std::string() : errors.front()));
    std::vector<rpg::FactionDef> factions(1);
    factions[0].id = "player";
    auto table = rpg::FactionTable::build(factions);
    REQUIRE(table);
    rpg::AbilitySystem abilitySystem(
        scene, std::make_shared<const rpg::AbilityLibrary>(std::move(*abilityLib)),
        std::make_shared<const rpg::FactionTable>(std::move(*table)));

    auto& reg = scene.registry();
    const entt::entity hero = scene.spawn({40.0f, 40.0f, 0.0f});
    reg.emplace<obskur::scene::Name>(hero).name = "hero";
    reg.emplace<obskur::physics::Body>(hero);
    reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(sheet)});
    reg.emplace<rpg::Inventory>(hero, rpg::Inventory(4));
    reg.emplace<rpg::Abilities>(hero).known = "roll";
    const entt::entity rock = scene.spawn({0.0f, 0.0f, 0.0f});

    ScriptHost host(vfs);
    host.services().items = &*items;
    host.services().abilities = &abilitySystem;
    host.attach(scene);
    const auto eval = [&](const std::string& code) {
        std::string out;
        const bool ok = host.repl(code, &out);
        CHECK_MESSAGE(ok, (code + " -> " + out));
        return out;
    };
    const std::string rockId = std::to_string(entt::to_integral(rock));

    // Stats.
    CHECK(eval("stats.get(find('hero'), 'hp')") == "= 100.0");
    CHECK(eval("stats.damage(find('hero'), 'hp', 40)") == "= 40.0");
    CHECK(eval("stats.current(find('hero'), 'hp')") == "= 60.0");
    CHECK(eval("stats.heal(find('hero'), 'hp', 15)") == "= 15.0");
    CHECK(eval("stats.has(find('hero'), 'luck')") == "= false");
    CHECK(eval("stats.get(find('hero'), 'luck')") == "= nil");
    CHECK(eval("stats.get(entity(" + rockId + "), 'hp')") == "= nil");
    eval("buff = stats.add_modifier(find('hero'), { stat = 'hp', value = 0.5, kind = 'percent', "
         "source = 'blessing' })");
    CHECK(eval("stats.get(find('hero'), 'hp')") == "= 150.0");
    CHECK(eval("stats.base(find('hero'), 'hp')") == "= 100.0");
    CHECK(eval("stats.remove_source(find('hero'), 'blessing')") == "= 1");
    CHECK(eval("stats.get(find('hero'), 'hp')") == "= 100.0");
    CHECK(eval("stats.set_level(find('hero'), 3)") == "= true");
    CHECK(eval("stats.level(find('hero'))") == "= 3");

    // Inventory.
    CHECK(eval("inventory.add(find('hero'), 'potion', 7)") == "= 0");
    CHECK(eval("inventory.count(find('hero'), 'potion')") == "= 7");
    CHECK(eval("inventory.add(find('hero'), 'gold', 250)") == "= 0");
    CHECK(eval("inventory.purse(find('hero'), 'gold')") == "= 250");
    CHECK(eval("#inventory.items(find('hero'))") == "= 2"); // stacks of 5 and 2
    CHECK(eval("inventory.has(find('hero'), 'potion', 8)") == "= false");
    CHECK(eval("inventory.remove(find('hero'), 'potion', 2)") == "= 2");
    eval("stats.damage(find('hero'), 'hp', 50)");
    eval("used, raised = inventory.use(find('hero'), 'potion')");
    CHECK(eval("used") == "= true");
    CHECK(eval("raised[1]") == "= drank");
    CHECK(eval("stats.current(find('hero'), 'hp')") == "= 55.0"); // 75 - 50 + 30
    CHECK(eval("inventory.count(find('hero'), 'potion')") == "= 4");
    CHECK(eval("inventory.capacity(find('hero'))") == "= 4");
    CHECK(eval("inventory.count(entity(" + rockId + "), 'potion')") == "= nil");
    CHECK(reg.get<rpg::Inventory>(hero).count("potion") == 4);

    // Abilities.
    CHECK(eval("abilities.knows(find('hero'), 'focus')") == "= false");
    CHECK(eval("abilities.use(find('hero'), 'focus')") == "= unknown");
    CHECK(eval("abilities.learn(find('hero'), 'focus')") == "= true");
    CHECK(eval("abilities.learn(find('hero'), 'nonsense')") == "= false");
    CHECK(reg.get<rpg::Abilities>(hero).known == "roll focus");
    CHECK(eval("abilities.use(find('hero'), 'focus')") == "= cost"); // 20 mp, needs 50
    CHECK(eval("abilities.use(find('hero'), 'roll', 80, 40)") == "= used");
    CHECK(eval("abilities.current(find('hero'))") == "= roll");
    CHECK(eval("abilities.cooldown(find('hero'), 'roll')") == "= 0.5");
    CHECK(eval("#abilities.known(find('hero'))") == "= 2");
    CHECK(eval("abilities.forget(find('hero'), 'focus')") == "= true");
    CHECK(reg.get<rpg::Abilities>(hero).known == "roll");
}

TEST_CASE("Lua starts, advances and reads quests") {
    namespace rpg = obskur::rpg;
    obskur::data::Records records;
    rpg::registerQuestRecords(records);
    obskur::data::RecordSource source;
    source.list = [](std::string_view folder) {
        return std::vector<std::string>{std::string(folder) + "/q.json"};
    };
    source.read = [](std::string_view file) -> std::optional<std::string> {
        if (file == "data/quests/q.json") return R"({"bell": {"stages": "ring, rest"}})";
        return R"({"bell.ring": {"objectives": "custom rung"}, "bell.rest": {}})";
    };
    CHECK(records.load(source).empty());
    rpg::WorldState world;
    obskur::assets::Vfs vfs;
    obskur::scene::Scene scene; // outlives the tracker, which listens to it
    rpg::QuestTracker quests(records, world);
    quests.attach(scene);
    ScriptHost host(vfs);
    host.services().quests = &quests;
    host.attach(scene);
    const auto eval = [&](const std::string& code) {
        std::string out;
        const bool ok = host.repl(code, &out);
        CHECK_MESSAGE(ok, (code + " -> " + out));
        return out;
    };
    CHECK(eval("quests.state('bell')") == "= nil");
    CHECK(eval("quests.start('bell')") == "= true");
    CHECK(eval("quests.state('bell')") == "= active");
    CHECK(eval("quests.stage('bell')") == "= ring");
    CHECK(eval("quests.tracked()") == "= bell");
    CHECK(eval("quests.complete_objective('bell', 'rung')") == "= true");
    CHECK(eval("quests.stage('bell')") == "= rest");
    CHECK(eval("quests.advance('bell')") == "= true");
    CHECK(eval("quests.state('bell')") == "= completed");
    CHECK(eval("quests.set_stage('nothing', 'x')") == "= false");
    host.detach();
}
