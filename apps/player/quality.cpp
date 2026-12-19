// Fixed camera sweep for comparing lighting costs on the same renderer.
#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "gfx/capture_info.hpp"
#include "gfx/texture_memory.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace {
using namespace obskur;
using Json = nlohmann::json;

bool capture(render::Quality quality, glm::ivec2 resolution, Json& out) {
    const std::filesystem::path src(OBSKUR_SOURCE_DIR);
    auto desc =
        playerMain({}, nullptr, (src / "games/courtyard-dusk").string(), (src / "assets").string());
    desc.render.resolution = resolution;
    desc.render.scaleMode = ScaleMode::IntegerLetterbox;
    desc.window.width = resolution.x;
    desc.window.height = resolution.y;
    auto engine = Engine::create(desc, {.hidden = true, .audio = false, .quality = quality});
    if (!engine || !desc.start) return false;
    const auto info = gfx::captureInfo();
    if (info.timerBits <= 0) {
        std::cerr << "Elapsed timer queries unavailable\n";
        return false;
    }
    desc.start(*engine);
    if (engine->startupFailed()) return false;
    engine->assets().waitAll();
    if (engine->players().size() != 1) return false;
    auto& scene = engine->scene();
    scene.camera().stopFollowing();
    auto& env = scene.environment();
    env.terrainShadows = true;
    env.bloomIntensity = 1.5f;
    env.fogHeight = 30.f;
    env.fogDensity = .03f;
    auto& passes = engine->pipeline().passes();
    constexpr int warmup = 16, frames = 120;
    std::vector<std::string> names;
    for (const auto& pass : passes) names.push_back(pass->name());
    names.insert(names.end(), {"ui", "output", "total"});
    std::vector<std::vector<double>> samples(names.size());
    Json path = Json::array();
    std::uint64_t startupPeak = 0;
    for (int i = -warmup; i < frames; ++i) {
        if (i == 0) {
            startupPeak = gfx::textureMemory().peak;
            gfx::resetTexturePeak();
        }
        SDL_PumpEvents();
        const float x = float(std::max(i, 0) - 60) * .5f;
        engine->camera().position = {x, 132.f + x * .25f};
        if (!engine->step(1)) return false;
        const auto timings = engine->finishPassTimings();
        if (timings.size() + 1 != names.size()) return false;
        if (i < 0) continue;
        for (std::size_t j = 0; j < timings.size(); ++j) samples[j].push_back(timings[j]);
        samples.back().push_back(std::accumulate(timings.begin(), timings.end(), 0.0));
        const auto origin = engine->cameraView().origin;
        path.push_back({origin.x, origin.y});
    }
    const auto world = engine->worldLayout().targetSize;
    const auto pixels = engine->framebufferSize();
    if (pixels.x <= 0 || pixels.y <= 0 || engine->outputLayout().targetSize != resolution ||
        world != glm::ivec2(960, 540))
        return false;
    out = {{"renderer", info.renderer},
           {"vendor", info.vendor},
           {"gl", info.version},
           {"timerBits", info.timerBits},
           {"viewport", {resolution.x, resolution.y}},
           {"drawablePixels", {pixels.x, pixels.y}},
           {"worldTarget", {world.x, world.y}},
           {"warmup", warmup},
           {"frames", frames},
           {"cameraOrigins", std::move(path)},
           {"stateHash", std::to_string(scene::stateHash(scene))},
           {"peakResidentTextureBytes", nullptr}};
    const auto& memory = gfx::textureMemory();
    auto& storage = out["textureStorage"];
    storage = {{"startupPeakBytes", startupPeak},
               {"peakBytes", memory.peak},
               {"currentBytes", memory.current},
               {"count", memory.live.size()}};
    for (std::size_t i = 0; i < memory.byGroup.size(); ++i)
        storage["byGroup"][gfx::kTextureGroups[i]] = memory.byGroup[i];
    for (const auto& [id, tex] : memory.live) {
        storage["textures"].push_back(
            {{"id", id},
             {"label", tex.label},
             {"group", gfx::kTextureGroups[static_cast<std::size_t>(tex.group)]},
             {"extent", {tex.extent.x, tex.extent.y, tex.extent.z}},
             {"bytes", tex.bytes}});
    }
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto stats = render::summarizeTimings(samples[i]);
        if (!stats) return false;
        const auto& name = names[i];
        out["timings"][name] = {{"medianMs", stats->medianMs},
                                {"p95Ms", stats->p95Ms},
                                {"samplesMs", std::move(samples[i])}};
    }
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: obskur_quality full|soft|balanced|low 240|640|1280 new-report.json\n";
        return 1;
    }
    const auto quality = obskur::render::parseQuality(argv[1]);
    const std::string width = argv[2];
    const int w = width == "240" ? 240 : width == "640" ? 640 : width == "1280" ? 1280 : 0;
    if (!quality || !w || std::filesystem::exists(argv[3])) {
        std::cerr << "Choose a valid preset, width and unused output path\n";
        return 1;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    nlohmann::json report;
    if (!obskur::gfx::setTextureTracking(true)) return 1;
    const bool ok = capture(*quality, {w, w * 9 / 16}, report);
    SDL_Quit();
    if (!ok || !obskur::gfx::textureMemory().live.empty()) {
        std::cerr << "Incomplete capture\n";
        return 1;
    }
    report["preset"] = argv[1];
    std::ofstream file(argv[3]);
    file << report.dump(2) << '\n';
    file.close();
    if (!file) {
        std::cerr << "Cannot write report\n";
        return 1;
    }
    return 0;
}
