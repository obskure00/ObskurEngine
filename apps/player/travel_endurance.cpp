// M25.5. Run against the disposable project and isolated preferences from travel_endurance.py.
#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "gfx/capture_info.hpp"
#include "gfx/texture_memory.hpp"
#include "resident_memory.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/items/items.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/quests/quests.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
using namespace obskur;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Events {
    int opened = 0, deaths = 0;
    void onOpen(const rpg::ChestOpened&) { ++opened; }
    void onDeath(const rpg::Died&) { ++deaths; }
};

void checkTown(Engine& engine, bool first) {
    auto& scene = engine.scene();
    auto& reg = scene.registry();
    const auto hero = engine.projectActors()->party.leader();
    auto chests = reg.view<rpg::Chest>();
    auto doors = reg.view<rpg::Door>();
    require(chests.size() == 1 && doors.size() == 1, "missing town props");
    const auto chest = chests.front();
    const auto door = doors.front();
    if (first) {
        (void)reg.get_or_emplace<rpg::Inventory>(hero);
        require(!reg.get<rpg::Chest>(chest).opened && reg.get<rpg::Door>(door).spawn.empty(),
                "town already looted");
        require(engine.world().setPersistentField(reg, door, "Door", "spawn",
                                                  scene::FieldValue::ofText("start")),
                "door change failed");
        require(engine.quests().start("route") && engine.quests().advance("route"), "quest failed");
    }
    require(reg.get<rpg::Chest>(chest).opened == !first, "chest reset");
    // Try to loot again on every return, even if the interaction prompt is disabled.
    scene.events().enqueue(rpg::Interacted{hero, chest, "open"});
    require(engine.step(3), "interaction failed");
    require(reg.get<rpg::Chest>(chest).opened && reg.get<rpg::Door>(door).spawn == "start",
            "lost town delta");
}

Json resources(Engine& engine) {
    auto& scene = engine.scene();
    auto& reg = scene.registry();
    auto& assets = engine.assets();
    std::size_t maps = 0;
    std::uint64_t refs = 0;
    for (auto id : assets.liveIds()) {
        if (assets.path(id).ends_with(".tmj")) ++maps;
        refs += assets.refCount(id);
    }
    std::set<entt::entity> owned;
    for (auto e : engine.mapInstance().entities) {
        require(reg.valid(e) && owned.insert(e).second, "invalid map ownership");
    }
    const auto& party = engine.projectActors()->party;
    for (auto e : party.members()) {
        require(reg.valid(e) && owned.insert(e).second, "invalid party ownership");
    }
    const auto entities = reg.storage<entt::entity>().free_list();
    require(owned.size() == entities, "orphaned entity");
    require(maps == 1 && assets.pendingCount() == 0, "destination retained");
    const auto& textures = gfx::textureMemory();
    return {{"maps", maps},
            {"entities", entities},
            {"bodies", scene.physics().bodyCount()},
            {"party", party.members().size()},
            {"assets", assets.liveCount()},
            {"references", refs},
            {"assetListeners", assets.listenerCount()},
            {"worldListeners", engine.world().listenerCount()},
            {"systems", scene.systems().size()},
            {"textures", textures.live.size()},
            {"textureBytes", textures.current}};
}

Json crossing(Engine& engine, int phase, const Events& events) {
    auto& scene = engine.scene();
    auto& reg = scene.registry();
    if (phase == 0 || phase == 5) {
        auto& party = engine.projectActors()->party;
        if (phase == 0) {
            auto mate = scene.spawn();
            auto& member = reg.emplace<rpg::PartyMember>(mate);
            member.key = "fenn";
            member.brain.clear();
            require(party.join(mate), "companion join failed");
        } else {
            require(party.members().size() == 2, "missing companion");
            auto mate = party.members().back();
            require(reg.get<rpg::PartyMember>(mate).key == "fenn" && party.leave(mate),
                    "companion leave failed");
            reg.destroy(mate);
        }
    }
    const auto warp = engine.mapInstance().warps.at(0);
    const bool prepared = phase % 2 == 0;
    if (prepared) {
        scene.environment().rain = 0.5f;
        require(engine.prepareTravel(warp.targetMap, warp.targetSpawn), "preparation refused");
        for (int i = 0; i < 3 && engine.travelState() == Engine::TravelState::Loading; ++i) {
            engine.assets().waitAll();
            require(engine.step(0), "preparation frame failed");
        }
        require(engine.queuePreparedTravel(), "preparation incomplete");
    }
    const auto start = Clock::now();
    if (!prepared)
        require(engine.travel(warp.targetMap, warp.targetSpawn, std::nullopt), "warp failed");
    require(engine.step(1), "arrival failed");
    const auto total = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    require(engine.tiledMap()->path == warp.targetMap && engine.mapInfo().indoor == prepared,
            "wrong destination");
    require(scene.environment().rain == (prepared ? 0.0f : 0.5f), "weather mismatch");
    const auto load = engine.lastTravelMs();
    if (!prepared) checkTown(engine, false);
    if (phase == 4) {
        const int before = events.deaths;
        require(engine.saveSlot("slot1"), "checkpoint failed");
        const auto player = engine.projectActors()->party.leader();
        reg.get<rpg::Stats>(player).block.damage("hp", 100000);
        require(engine.step(4) && events.deaths == before + 1, "missing or repeated death");
        require(engine.loadSlot("slot1"), "recovery failed");
    }
    engine.assets().waitAll();
    require(engine.step(2), "settle failed");
    const auto hero = engine.projectActors()->party.leader();
    require(reg.get<rpg::Stats>(hero).block.current("hp") > 0 &&
                reg.get<rpg::Inventory>(hero).count("key") == 1 && events.opened == 1 &&
                engine.quests().state("route") == rpg::QuestState::Completed &&
                engine.world().flag("route.won"),
            "lost progress or repeated loot");
    return {{"phase", phase},
            {"map", warp.targetMap},
            {"loadMs", load},
            {"arrivalMs", total},
            {"rain", scene.environment().rain},
            {"deaths", events.deaths},
            {"opened", events.opened},
            {"resources", resources(engine)},
            {"residentBytes", residentBytes()}};
}

Json measure(const std::string& project, const std::string& prefs) {
    auto desc = playerMain({}, nullptr, project,
                           (std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets").string());
    desc.assets.workers = 1;
    desc.render.resolution = {320, 180};
    desc.window.width = 320;
    desc.window.height = 180;
    Events events;
    auto e = Engine::create(
        desc, {.hidden = true, .captureFrames = true, .audio = false, .prefPath = prefs});
    require(e && desc.start, "startup failed");
    desc.start(*e);
    require(!e->startupFailed() && e->projectActors() && e->tiledMap(),
            "invalid endurance project");
    require(e->setSaveProfile("endurance"), "profile failed");
    e->enableAutosave(false);
    rpg::ItemSystems items(e->scene(), e->projectActors()->definitions.items, &e->world());
    e->scene().events().sink<rpg::ChestOpened>().connect<&Events::onOpen>(events);
    e->scene().events().sink<rpg::Died>().connect<&Events::onDeath>(events);
    checkTown(*e, true);
    const auto info = gfx::captureInfo();
    Json report = {{"renderer", info.renderer}, {"gl", info.version}};
#ifdef OBSKUR_SANITIZERS
    report["sanitizers"] = true;
#else
    report["sanitizers"] = false;
#endif
    for (int i = 0; i < 120; ++i) {
        SDL_PumpEvents();
        auto sample = crossing(*e, i % 10, events);
        if (i >= 10) report[i < 20 ? "baseline" : "samples"].push_back(std::move(sample));
    }
    return report;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || !SDL_Init(SDL_INIT_VIDEO)) return 1;
    int result = 1;
    try {
        require(obskur::gfx::setTextureTracking(true), "cannot track textures");
        const auto report = measure(argv[1], argv[2]);
        require(obskur::gfx::textureMemory().live.empty(), "textures retained on shutdown");
        std::cout << "TRAVEL_ENDURANCE " << report.dump() << '\n';
        result = 0;
    } catch (const std::exception& ex) {
        std::cerr << "Travel endurance failed: " << ex.what() << '\n';
    }
    SDL_Quit();
    return result;
}
