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
    playtest_.verification = Playtest::Verification::Idle;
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
    const bool verifying = p.verification == Playtest::Verification::Running;
    if (!recording_ && !verifying) return;
    ++p.step;
    if (p.step % 60 == 0 || (verifying && p.hashes.contains(p.step))) {
        const auto value = playHash(*this, playtest_.saveVersion);
        if (!verifying)
            p.hashes[p.step] = value;
        else if (!p.hashes.contains(p.step) || p.hashes.at(p.step) != value) {
            log::error("Playtest diverged at step {}", p.step);
            p.verification = Playtest::Verification::Failed;
            return;
        }
    }
    if (verifying && replay_ && replayNext_ == replay_->size()) {
        p.verification = Playtest::Verification::Matched;
        log::info("Playtest matched {} hashes", p.hashes.size());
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
        // Validate before replacing the current capture. Every reported checkpoint
        // must be reachable exactly once, including the last partial second.
        const auto& checks = j.at("hashes");
        if (!checks.is_array()) return false;
        decltype(playtest_.hashes) hashes;
        for (const auto& pair : checks) {
            if (!pair.is_array() || pair.size() != 2 || !pair[0].is_number_unsigned() ||
                !pair[1].is_number_unsigned())
                return false;
            const auto step = pair[0].get<std::uint64_t>();
            if (step == 0 || step > rec->size() ||
                !hashes.emplace(static_cast<std::size_t>(step), pair[1].get<std::uint64_t>())
                     .second)
                return false;
        }
        if (!hashes.contains(rec->size())) return false;
        for (std::size_t step = 60; step <= rec->size(); step += 60)
            if (!hashes.contains(step)) return false;
        // A hidden player can run the entire recording in one frame. Resolve
        // initial sheets before the first tick can choose clip-driven behavior.
        assets_->waitAll();
        recording_.reset();
        playtest_.saveVersion = version;
        playtest_.hashes = std::move(hashes);
        playtest_.step = 0;
        playtest_.verification = Playtest::Verification::Running;
        playRecording(std::move(*rec));
        return true;
    } catch (const std::exception& e) {
        log::error("Cannot read playtest: {}", e.what());
        return false;
    }
}
} // namespace obskur
