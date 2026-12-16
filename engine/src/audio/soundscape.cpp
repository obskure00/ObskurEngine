#include "audio/soundscape.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::audio {
namespace {

constexpr float kBedRate = 4.0f; // volume units per second: a quarter second from 0 to 1
constexpr float kSilent = 1e-3f;

float approach(float value, float target, float step) {
    return value < target ? std::min(value + step, target) : std::max(value - step, target);
}

} // namespace

void Soundscape::drive(Voice& v, scene::AudioBus bus, float rate, float dt) {
    if (v.voice == kNoVoice) {
        if (v.target <= kSilent || !v.sound.ready()) return;
        if (!v.data)
            v.data = std::make_shared<const std::vector<std::uint8_t>>(v.sound.get().bytes);
        v.voice = engine_.newVoice();
        v.volume = 0.0f;
        engine_.send(
            Play{.voice = v.voice, .data = v.data, .bus = bus, .volume = 0.0f, .loop = true});
    }
    const float next = approach(v.volume, v.target, rate * dt);
    if (std::abs(next - v.volume) > 1e-5f) {
        v.volume = next;
        engine_.send(SetVoiceVolume{v.voice, v.volume});
    }
}

void Soundscape::update(const scene::Scene& scene, assets::AssetManager& assets, float dt) {
    const scene::Environment& env = scene.zonedEnvironment();
    dt = std::max(dt, 0.0f);

    // Ambience: every bed in the mix at its weight.
    for (auto& [path, bed] : beds_) bed.target = 0.0f;
    for (const scene::MixEntry& m : scene.zonedMix("ambience")) {
        if (m.value.empty()) continue;
        auto it = beds_.find(m.value);
        if (it == beds_.end())
            it = beds_.emplace(m.value, Voice{.sound = assets.load<assets::SoundFile>(m.value)})
                     .first;
        it->second.target = m.weight * std::max(env.ambienceVolume, 0.0f);
    }
    for (auto it = beds_.begin(); it != beds_.end();) {
        Voice& bed = it->second;
        drive(bed, scene::AudioBus::Ambience, kBedRate, dt);
        if (bed.target <= kSilent && bed.volume <= kSilent) {
            if (bed.voice != kNoVoice) engine_.send(Stop{bed.voice});
            it = beds_.erase(it);
        } else {
            ++it;
        }
    }

    // Music: the strongest track, crossfaded in time.
    std::string strongest;
    float best = 0.0f;
    for (const scene::MixEntry& m : scene.zonedMix("music")) {
        if (m.weight > best) {
            best = m.weight;
            strongest = m.value;
        }
    }
    if (music_ != strongest) {
        music_ = strongest;
        for (auto& [path, track] : tracks_) track.target = 0.0f;
        if (!strongest.empty())
            tracks_.emplace_back(strongest,
                                 Voice{.sound = assets.load<assets::SoundFile>(strongest)});
    }
    if (!tracks_.empty() && tracks_.back().first == strongest)
        tracks_.back().second.target = std::max(env.musicVolume, 0.0f);
    const float fadeRate = 1.0f / std::max(env.musicFade, 0.05f);
    for (auto& [path, track] : tracks_) drive(track, scene::AudioBus::Music, fadeRate, dt);
    std::erase_if(tracks_, [this](auto& entry) {
        Voice& t = entry.second;
        const bool gone = t.target <= kSilent && t.volume <= kSilent;
        if (gone && t.voice != kNoVoice) engine_.send(Stop{t.voice});
        return gone;
    });

    // Muffle and reverb follow the zoned environment.
    if (std::abs(env.muffle - muffle_) > 1e-3f) {
        muffle_ = env.muffle;
        engine_.send(SetMuffle{muffle_});
    }
    const float r[3] = {env.reverb, env.reverbRoom, env.reverbDamping};
    if (std::abs(r[0] - reverb_[0]) > 1e-3f || std::abs(r[1] - reverb_[1]) > 1e-3f ||
        std::abs(r[2] - reverb_[2]) > 1e-3f) {
        std::copy(std::begin(r), std::end(r), std::begin(reverb_));
        engine_.send(SetReverb{r[0], r[1], r[2]});
    }
}

void Soundscape::clear() {
    for (auto& [path, bed] : beds_)
        if (bed.voice != kNoVoice) engine_.send(Stop{bed.voice});
    for (auto& [path, track] : tracks_)
        if (track.voice != kNoVoice) engine_.send(Stop{track.voice});
    beds_.clear();
    tracks_.clear();
    music_.clear();
    muffle_ = -1.0f;
    std::fill(std::begin(reverb_), std::end(reverb_), -1.0f);
}

float Soundscape::bedVolume(std::string_view path) const {
    const auto it = beds_.find(path);
    return it == beds_.end() || it->second.voice == kNoVoice ? 0.0f : it->second.volume;
}

const std::string& Soundscape::music() const {
    return music_;
}

} // namespace obskur::audio
