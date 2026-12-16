#pragma once

// A Freeverb-style stereo reverb (ARCHITECTURE.md §11, roadmap M9.2): eight damped comb filters
// in parallel and four allpass filters in series per channel, after Jezar's public-domain
// Freeverb, with the delay lengths scaled to the sample rate. It holds no miniaudio types, so
// it is tested on its own; the audio engine runs it as a node on the sfx and ambience buses.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::audio {

class Freeverb {
public:
    explicit Freeverb(std::uint32_t sampleRate = 48000);

    // mix: the wet share (0: the input passes untouched); room: the tail's length; damping:
    // how fast the highs die in the tail. All 0–1.
    void setParams(float mix, float room, float damping);
    float mix() const { return mix_; }

    // Interleaved stereo; in and out may be the same buffer. A null `in` is silence.
    void process(const float* in, float* out, std::size_t frames);
    // Empties the tail.
    void clear();

private:
    struct Comb {
        std::vector<float> buffer;
        std::size_t at = 0;
        float store = 0.0f;
        float process(float input, float feedback, float damp);
    };
    struct Allpass {
        std::vector<float> buffer;
        std::size_t at = 0;
        float process(float input);
    };
    std::array<Comb, 8> combL_, combR_;
    std::array<Allpass, 4> allL_, allR_;
    float mix_ = 0.0f;
    float feedback_ = 0.84f;
    float damp_ = 0.2f;
};

} // namespace obskur::audio
