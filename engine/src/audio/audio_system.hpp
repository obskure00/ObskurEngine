#pragma once

// Plays the scene's AudioSource components (ARCHITECTURE.md §11, roadmap M9.1). Once a frame,
// on the main thread, sync() compares the registry with the voices it started and sends the
// difference to the audio engine: Play for sources that start, Move for spatial ones, Stop for
// sources that stop or whose entity went. The listener sits at `listener` (the camera's centre,
// world). Sounds whose asset is still loading start once it is ready.

#include "audio/audio_engine.hpp"
#include "sim/assets/asset_manager.hpp"

#include <entt/entity/registry.hpp>
#include <glm/vec3.hpp>

#include <unordered_map>

namespace obskur::audio {

class AudioSystem {
public:
    explicit AudioSystem(AudioEngine& engine) : engine_(engine) {}

    void sync(entt::registry& registry, const assets::AssetManager& assets, glm::vec3 listener);
    // Stops every voice it started and forgets the cached sounds (a scene change).
    void clear();

    std::size_t trackedCount() const { return tracked_.size(); }

private:
    struct Tracked {
        VoiceId voice = kNoVoice;
        std::uint32_t sound = 0;
        bool playing = false; // the source's `playing` when last seen
        float volume = 1.0f;
    };
    Bytes bytesOf(const assets::AssetManager& assets, std::uint32_t sound);

    AudioEngine& engine_;
    std::unordered_map<entt::entity, Tracked> tracked_;
    std::unordered_map<std::uint32_t, Bytes> cache_;
};

} // namespace obskur::audio
