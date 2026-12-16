#pragma once

// Audio sources (ARCHITECTURE.md §11, roadmap M9.1). An AudioSource on an entity plays `sound` (a
// SoundFile asset) on a bus. Spatial sources play at the entity's Transform, heard from a
// listener at the camera's centre: full volume within minDistance, fading linearly to silence
// at maxDistance (world units), panned by where they lie across the screen. Non-spatial sources
// (music, UI) ignore position.
//
// The simulation only describes what should sound; the audio module (obskur_audio) starts,
// moves and stops the voices each frame (audio/audio_system.hpp). A source plays while
// `playing` is true: a looping one until it turns false or the entity goes, a one-shot once,
// and again each time `playing` goes false and back to true.

#include "sim/scene/reflect.hpp"

#include <cstdint>

namespace obskur::scene {

enum class AudioBus : std::uint8_t { Sfx = 0, Music = 1, Ambience = 2, Ui = 3 };
inline constexpr int kAudioBusCount = 4;

struct AudioSource {
    std::uint32_t sound = 0xFFFFFFFFu; // an assets::AssetId (SoundFile); none: silent
    AudioBus bus = AudioBus::Sfx;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playing = true;
    bool spatial = true;
    float minDistance = 24.0f;
    float maxDistance = 192.0f;
};
OBSKUR_COMPONENT(AudioSource, sound, bus, volume, pitch, loop, playing, spatial, minDistance,
                 maxDistance)

// Registers AudioSource (its `sound` is an asset field) and the AudioBus enum.
void registerAudioComponents();

} // namespace obskur::scene
