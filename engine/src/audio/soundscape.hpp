#pragma once

// The scene's soundscape (ARCHITECTURE.md §11, roadmap M9.2), driven by the zoned environment
// each frame:
// - **Ambience:** every bed in the zone mix at the camera's focus (Scene::zonedMix("ambience"))
//   loops on the ambience bus at its weight × ambienceVolume, so walking between zones
//   crossfades beds over the zones' fade distance. Beds load on demand and stop once silent.
// - **Music:** the strongest track of the music mix loops on the music bus at musicVolume. When
//   it changes, the old track fades out and the new one in over musicFade seconds.
// - **Muffle and reverb:** the zoned environment's muffle, reverb, reverbRoom and reverbDamping
//   go to the sfx and ambience buses' low-pass and reverb, so they blend with the zones too.
// Volumes ease toward their targets over a few frames, so nothing clicks.

#include "audio/audio_engine.hpp"
#include "sim/assets/sound.hpp"
#include "sim/scene/scene.hpp"

#include <map>
#include <string>
#include <vector>

namespace obskur::audio {

class Soundscape {
public:
    explicit Soundscape(AudioEngine& engine) : engine_(engine) {}

    // dt: seconds since the last update (the frame time).
    void update(const scene::Scene& scene, assets::AssetManager& assets, float dt);
    // Stops everything (a scene change).
    void clear();

    // For tests and demos: a bed's current volume (0 when not playing), the music track wanted
    // now (empty: none), and the tracks still sounding (one fading in, others fading out).
    float bedVolume(std::string_view path) const;
    const std::string& music() const;
    std::size_t tracksSounding() const { return tracks_.size(); }
    std::size_t beds() const { return beds_.size(); }

private:
    struct Voice {
        assets::Handle<assets::SoundFile> sound{};
        Bytes data{};
        VoiceId voice = kNoVoice;
        float volume = 0.0f; // as last sent
        float target = 0.0f;
    };
    // Starts v once its sound is ready; eases its volume toward the target at `rate` per second.
    void drive(Voice& v, scene::AudioBus bus, float rate, float dt);

    AudioEngine& engine_;
    std::map<std::string, Voice, std::less<>> beds_;
    std::vector<std::pair<std::string, Voice>> tracks_; // the newest last
    std::string music_; // the track wanted now
    float muffle_ = -1.0f;
    float reverb_[3] = {-1.0f, -1.0f, -1.0f};
};

} // namespace obskur::audio
