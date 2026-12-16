#include "audio/audio_system.hpp"

#include "sim/assets/sound.hpp"
#include "sim/scene/components.hpp"

#include <vector>

namespace obskur::audio {

Bytes AudioSystem::bytesOf(const assets::AssetManager& assets, std::uint32_t sound) {
    if (sound == assets::kNoAsset || assets.state(sound) != assets::AssetState::Ready)
        return nullptr;
    auto& cached = cache_[sound];
    if (!cached)
        cached = std::make_shared<const std::vector<std::uint8_t>>(
            assets.get<assets::SoundFile>(sound).bytes);
    return cached;
}

void AudioSystem::sync(entt::registry& registry, const assets::AssetManager& assets,
                       glm::vec3 listener) {
    engine_.send(SetListener{listener});

    // Sources whose entity or component went.
    for (auto it = tracked_.begin(); it != tracked_.end();) {
        if (!registry.valid(it->first) || !registry.all_of<scene::AudioSource>(it->first)) {
            engine_.send(Stop{it->second.voice});
            it = tracked_.erase(it);
        } else {
            ++it;
        }
    }

    auto view = registry.view<const scene::AudioSource>();
    for (const entt::entity e : view) {
        const scene::AudioSource& src = view.get<const scene::AudioSource>(e);
        const auto* transform = registry.try_get<const scene::Transform>(e);
        const glm::vec3 pos =
            transform ? glm::vec3{transform->x, transform->y, transform->z} : listener;
        auto it = tracked_.find(e);
        if (it != tracked_.end() && it->second.sound != src.sound) {
            engine_.send(Stop{it->second.voice}); // a new sound: start over
            tracked_.erase(it);
            it = tracked_.end();
        }
        if (it == tracked_.end() || (src.playing && !it->second.playing)) {
            if (!src.playing) {
                if (it == tracked_.end()) tracked_[e] = {kNoVoice, src.sound, false, src.volume};
                continue;
            }
            Bytes data = bytesOf(assets, src.sound);
            if (!data) continue; // still loading, or no sound
            if (it != tracked_.end()) engine_.send(Stop{it->second.voice});
            const VoiceId voice = engine_.newVoice();
            engine_.send(Play{.voice = voice,
                              .data = std::move(data),
                              .bus = src.bus,
                              .volume = src.volume,
                              .pitch = src.pitch,
                              .loop = src.loop,
                              .spatial = src.spatial,
                              .position = pos,
                              .minDistance = src.minDistance,
                              .maxDistance = src.maxDistance});
            tracked_[e] = {voice, src.sound, true, src.volume};
            continue;
        }
        Tracked& t = it->second;
        if (!src.playing && t.playing) {
            engine_.send(Stop{t.voice});
            t.voice = kNoVoice;
            t.playing = false;
            continue;
        }
        if (!t.playing) continue;
        if (src.spatial) engine_.send(Move{t.voice, pos});
        if (src.volume != t.volume) {
            engine_.send(SetVoiceVolume{t.voice, src.volume});
            t.volume = src.volume;
        }
    }
}

void AudioSystem::clear() {
    for (const auto& [e, t] : tracked_)
        if (t.voice != kNoVoice) engine_.send(Stop{t.voice});
    tracked_.clear();
    cache_.clear();
}

} // namespace obskur::audio
