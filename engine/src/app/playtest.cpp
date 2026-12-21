#include "app/engine.hpp"
#include "core/hash.hpp"
#include "core/log.hpp"
#include "rpg/save/save.hpp"
#include "sim/scene/state_hash.hpp"
#include <fstream>
namespace obskur {
void Engine::startCapture() {
    playtest_.hashes.clear();
    playtest_.saveVersion = 3;
    playtest_.step = 0;
    playtest_.failed = playtest_.verifying = false;
    startRecording();
}
namespace {
std::uint64_t playHash(Engine& e, int version) {
    auto state = e.saveData();
    if (version == 2) {
        // Original recordings hashed the full v2 snapshot. Keep their hashes and input intact.
        auto legacy = nlohmann::json::parse(state);
        legacy.erase("encounters");
        legacy["version"] = 2;
        state = legacy.dump();
    }
    Fnv1a64 hash;
    hash.u64(scene::stateHash(e.scene()));
    hash.bytes({reinterpret_cast<const std::uint8_t*>(state.data()), state.size()});
    return hash.value();
}
} // namespace
void Engine::captureStep() {
    auto& p = playtest_;
    if (!recording_ && !p.verifying) return;
    ++p.step;
    if (p.step % 60 == 0 || (p.verifying && p.hashes.contains(p.step))) {
        const auto value = playHash(*this, playtest_.saveVersion);
        if (!p.verifying)
            p.hashes[p.step] = value;
        else if (!p.hashes.contains(p.step) || p.hashes.at(p.step) != value) {
            log::error("Playtest diverged at step {}", p.step);
            p.failed = true;
        }
    }
    if (p.verifying && replay_ && replayNext_ == replay_->size()) {
        p.verifying = false;
        if (!p.failed) log::info("Playtest matched {} hashes", p.hashes.size());
    }
}
bool Engine::writeReport(const std::filesystem::path& path) {
    if (!recording_ || recording_->empty() || lastFrame_.pixels.empty()) return false;
    std::string logText;
    for (auto& line : log::history()) logText += line.text + "\n";
    auto checks = playtest_.hashes;
    checks[recording_->size()] = playHash(*this, playtest_.saveVersion);
    nlohmann::json j = {{"saveVersion", playtest_.saveVersion},
                        {"input", nlohmann::json::parse(recording_->toJson())},
                        {"hashes", checks}};
    if (!rpg::writeAtomic(path / "save.json", saveData()) ||
        !rpg::writeAtomic(path / "replay.json", j.dump()) ||
        !rpg::writeAtomic(path / "session.log", logText) ||
        !assets::savePng(lastFrame_, path / "screen.png"))
        return false;
    log::info("Playtest saved to {}", path.string());
    return true;
}
bool Engine::replayCapture(const std::filesystem::path& file) {
    try {
        std::ifstream in(file);
        auto j = nlohmann::json::parse(in);
        int version = 2;
        if (const auto it = j.find("saveVersion"); it != j.end()) {
            if (!it->is_number_unsigned()) return false;
            const auto value = it->get<std::uint64_t>();
            if (value != 2 && value != 3) return false;
            version = static_cast<int>(value);
        }
        std::string why;
        auto rec = input::InputRecording::fromJson(j.at("input").dump(), &why);
        if (!rec || rec->empty()) return false;
        auto hashes = j.at("hashes").get<decltype(playtest_.hashes)>();
        for (std::size_t step = 60; step <= rec->size(); step += 60)
            if (!hashes.contains(step)) return false;
        // A hidden player can run the entire recording in one frame. Resolve
        // initial sheets before the first tick can choose clip-driven behavior.
        assets_->waitAll();
        recording_.reset();
        playtest_.saveVersion = version;
        playtest_.hashes = std::move(hashes);
        playtest_.failed = false;
        playtest_.step = 0;
        playtest_.verifying = true;
        playRecording(std::move(*rec));
        return true;
    } catch (const std::exception& e) {
        log::error("Cannot read playtest: {}", e.what());
        return false;
    }
}
} // namespace obskur
