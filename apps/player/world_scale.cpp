// M25.1. Run each policy in its own process so previous runs cannot warm the allocator.
#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "gfx/capture_info.hpp"
#include "rpg/ai/enemies.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace {
using namespace obskur;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

std::uint64_t residentBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return counters.WorkingSetSize;
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info),
                  &count) == KERN_SUCCESS)
        return info.resident_size;
#elif defined(__linux__)
    std::uint64_t total = 0, resident = 0;
    const auto page = sysconf(_SC_PAGESIZE);
    if (page > 0 && std::ifstream("/proc/self/statm") >> total >> resident)
        return resident * static_cast<std::uint64_t>(page);
#endif
    return 0;
}

double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Four frames per 32-cell section. An ordinary map spans several sections. The
// window experiment swaps a single finite section at every boundary instead.
bool lap(Engine& engine, bool preload, Json& samples) {
    const auto start = engine.tiledMap()->path;
    for (int crossing = 0; crossing < 13; ++crossing) {
        const auto size = engine.tiledMap()->size;
        if (engine.mapInstance().warps.size() != 1 || size.y != 32 ||
            (size.x != 32 && size.x != 128))
            return false;
        const auto warp = engine.mapInstance().warps.front();
        assets::Handle<world::TiledMap> next;
        Json frames = Json::array();
        std::uint64_t peak = 0;
        const int sections = size.x / 32;
        for (int i = 0; i < sections * 4; ++i) {
            SDL_PumpEvents();
            const auto before = Clock::now();
            if (i % 4 == 0) {
                const auto players = engine.players();
                const auto name = "section" + std::to_string(i / 4);
                if (players.size() != 1 || !engine.placeAtSpawn(players.front(), name))
                    return false;
            }
            if (preload && i == sections * 4 - 4)
                next = engine.assets().load<world::TiledMap>(warp.targetMap);
            if (!engine.step(1)) return false;
            frames.push_back(elapsed(before));
            peak = std::max(peak, residentBytes());
        }
        if (preload && (!next.valid() || next.path() != warp.targetMap)) return false;
        const bool ready = next.ready();
        const auto before = Clock::now();
        if (!engine.travel(warp.targetMap, warp.targetSpawn, std::nullopt) || !engine.step(1))
            return false;
        const auto first = elapsed(before);
        const auto resident = residentBytes();
        const auto& reg = engine.scene().registry();
        const auto enemies = reg.view<rpg::Enemy>().size();
        std::size_t plants = 0;
        for (auto e : engine.mapInstance().entities)
            if (reg.valid(e) && reg.all_of<scene::Sprite>(e)) ++plants;
        if (!resident || engine.tiledMap()->path != warp.targetMap ||
            !engine.spawnPoint(warp.targetSpawn))
            return false;
        samples.push_back({{"map", warp.targetMap},
                           {"ready", ready},
                           {"loadMs", engine.lastTravelMs()},
                           {"firstFrameMs", first},
                           {"approachMs", std::move(frames)},
                           {"residentBytes", resident},
                           {"approachPeakBytes", peak},
                           {"indoor", engine.mapInfo().indoor},
                           {"enemies", enemies},
                           {"plants", plants}});
        if (warp.targetMap == start) return true;
    }
    return false;
}

bool measure(const std::string& project, bool preload, Json& report) {
    const auto assetRoot = std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets";
    auto desc = playerMain({}, nullptr, project, assetRoot.string());
    desc.assets.workers = 1;
    desc.render.resolution = {320, 180};
    desc.window.width = 320;
    desc.window.height = 180;
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true, .audio = false});
    if (!engine || !desc.start) return false;
    desc.start(*engine);
    if (engine->startupFailed() || !engine->tiledMap()) return false;
    engine->enableAutosave(false);
    const auto info = gfx::captureInfo();
    Json warm;
    if (!lap(*engine, preload, warm)) return false;
    report = {
        {"renderer", info.renderer}, {"gl", info.version}, {"baselineBytes", residentBytes()}};
    for (int i = 0; i < 3; ++i)
        if (!lap(*engine, preload, report["samples"])) return false;
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3 || (std::string(argv[2]) != "warp" && std::string(argv[2]) != "preload")) {
        std::cerr << "Use tests/world_scale.py to run the experiment\n";
        return 1;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    Json report;
    const bool ok = measure(argv[1], std::string(argv[2]) == "preload", report);
    SDL_Quit();
    if (!ok) {
        std::cerr << "Incomplete world scale capture\n";
        return 1;
    }
    std::cout << "WORLD_SCALE " << report.dump() << '\n';
    return 0;
}
