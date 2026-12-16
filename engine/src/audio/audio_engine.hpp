#pragma once

// The audio engine (ARCHITECTURE.md §11, roadmap M9.1): miniaudio's ma_engine with sound groups
// as buses, master ← {sfx, music, ambience, ui}, and voices that play SoundFile bytes through
// miniaudio's decoders, optionally positioned relative to a listener.
//
// Threading: the game sends commands through a lock-free single-producer queue (send); pump()
// drains it on the thread that owns the engine and is the only code that calls miniaudio. The
// mixer runs on miniaudio's own device thread and never sees the registry or the queue.
//
// Without an output device (options.device false, or no device to open) the engine mixes only
// when asked: render() pulls frames, so tests can listen to it headless and deterministically.

#include "sim/scene/audio_source.hpp"

#include <glm/vec3.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <variant>
#include <vector>

namespace obskur::audio {

using VoiceId = std::uint32_t;
inline constexpr VoiceId kNoVoice = 0;

using Bytes = std::shared_ptr<const std::vector<std::uint8_t>>;

// Commands (the queue's items).
struct Play {
    VoiceId voice = kNoVoice;
    Bytes data; // an encoded file (WAV, FLAC, MP3, OGG)
    scene::AudioBus bus = scene::AudioBus::Sfx;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool spatial = false;
    glm::vec3 position{0.0f}; // world
    float minDistance = 24.0f;
    float maxDistance = 192.0f;
};
struct Stop {
    VoiceId voice = kNoVoice;
};
struct Move {
    VoiceId voice = kNoVoice;
    glm::vec3 position{0.0f}; // world
};
struct SetVoiceVolume {
    VoiceId voice = kNoVoice;
    float volume = 1.0f;
};
struct SetBusVolume {
    scene::AudioBus bus = scene::AudioBus::Sfx;
    float volume = 1.0f;
};
struct SetMasterVolume {
    float volume = 1.0f;
};
struct SetListener {
    glm::vec3 position{0.0f}; // world
};
// The sfx and ambience buses' low-pass (M9.2): 0 open … 1 heavily muffled.
struct SetMuffle {
    float muffle = 0.0f;
};
// Their reverb (M9.2): wet mix, room size and damping, 0–1.
struct SetReverb {
    float mix = 0.0f;
    float room = 0.5f;
    float damping = 0.5f;
};
using Command = std::variant<std::monostate, Play, Stop, Move, SetVoiceVolume, SetBusVolume,
                             SetMasterVolume, SetListener, SetMuffle, SetReverb>;

// The low-pass cutoff for a muffle amount: 20 kHz at 0 down to 600 Hz at 1, log-spaced.
float muffleCutoff(float muffle);

// World to audio space: x across the screen (right +), z down it, y up, in projected pixels
// (x − y, (x + y) / 2, z). The listener faces up the screen, so a sound right of the listener on
// screen plays right.
glm::vec3 audioSpace(glm::vec3 world);

struct EngineOptions {
    bool device = true; // false: no output device; mix through render()
    std::uint32_t sampleRate = 48000;
    std::uint32_t channels = 2;
};

class AudioEngine {
public:
    // nullptr if miniaudio cannot start even without a device (logged). With options.device,
    // a missing or failing device falls back to no device (logged), so the game runs silent.
    static std::unique_ptr<AudioEngine> create(const EngineOptions& options = {});
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool hasDevice() const;
    std::uint32_t sampleRate() const;
    std::uint32_t channels() const;

    // Producer side (one thread, normally the game's). A fresh voice id for a Play.
    VoiceId newVoice();
    // Queues a command; false (logged once per pump) when the queue is full.
    bool send(Command command);

    // Consumer side (the owning thread): applies the queued commands, then releases one-shot
    // voices that reached their end. Returns the number of commands applied.
    std::size_t pump();

    // The muffle and reverb mix as last applied.
    float muffle() const;
    float reverbMix() const;

    // Voices alive (started and not yet released).
    std::size_t voiceCount() const;
    // True while the voice exists and has not reached its end.
    bool playing(VoiceId voice) const;

    // Mixes the next frames into `out` (interleaved, channels() per frame) and returns the
    // frames written. Only without a device; returns 0 otherwise.
    std::size_t render(std::span<float> out);

private:
    struct Impl;
    explicit AudioEngine(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace obskur::audio
