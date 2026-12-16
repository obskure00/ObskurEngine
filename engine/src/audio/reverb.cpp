#include "audio/reverb.hpp"

#include <algorithm>

namespace obskur::audio {
namespace {

// Freeverb's tunings at 44.1 kHz; the right channel's are longer by kSpread.
constexpr std::array<int, 8> kComb{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr std::array<int, 4> kAllpass{556, 441, 341, 225};
constexpr int kSpread = 23;
constexpr float kFixedGain = 0.015f;
constexpr float kScaleWet = 3.0f;

std::size_t scaled(int samples, std::uint32_t rate) {
    return std::max<std::size_t>(1, static_cast<std::size_t>(samples) * rate / 44100u);
}

} // namespace

float Freeverb::Comb::process(float input, float feedback, float damp) {
    const float output = buffer[at];
    store = output * (1.0f - damp) + store * damp;
    buffer[at] = input + store * feedback;
    if (++at == buffer.size()) at = 0;
    return output;
}

float Freeverb::Allpass::process(float input) {
    const float delayed = buffer[at];
    buffer[at] = input + delayed * 0.5f;
    if (++at == buffer.size()) at = 0;
    return delayed - input;
}

Freeverb::Freeverb(std::uint32_t sampleRate) {
    for (std::size_t i = 0; i < kComb.size(); ++i) {
        combL_[i].buffer.assign(scaled(kComb[i], sampleRate), 0.0f);
        combR_[i].buffer.assign(scaled(kComb[i] + kSpread, sampleRate), 0.0f);
    }
    for (std::size_t i = 0; i < kAllpass.size(); ++i) {
        allL_[i].buffer.assign(scaled(kAllpass[i], sampleRate), 0.0f);
        allR_[i].buffer.assign(scaled(kAllpass[i] + kSpread, sampleRate), 0.0f);
    }
}

void Freeverb::setParams(float mix, float room, float damping) {
    mix_ = std::clamp(mix, 0.0f, 1.0f);
    feedback_ = 0.7f + 0.28f * std::clamp(room, 0.0f, 1.0f);
    damp_ = 0.4f * std::clamp(damping, 0.0f, 1.0f);
}

void Freeverb::clear() {
    for (auto* bank : {&combL_, &combR_})
        for (Comb& c : *bank) {
            std::fill(c.buffer.begin(), c.buffer.end(), 0.0f);
            c.store = 0.0f;
        }
    for (auto* bank : {&allL_, &allR_})
        for (Allpass& a : *bank) std::fill(a.buffer.begin(), a.buffer.end(), 0.0f);
}

void Freeverb::process(const float* in, float* out, std::size_t frames) {
    if (mix_ <= 0.0f) { // dry: pass through (the tail is dropped)
        if (in == nullptr) {
            std::fill(out, out + 2 * frames, 0.0f);
        } else if (in != out) {
            std::copy(in, in + 2 * frames, out);
        }
        return;
    }
    const float wet = mix_ * kScaleWet;
    const float dry = 1.0f - 0.5f * mix_;
    for (std::size_t f = 0; f < frames; ++f) {
        const float l = in ? in[2 * f] : 0.0f;
        const float r = in ? in[2 * f + 1] : 0.0f;
        const float input = (l + r) * kFixedGain;
        float wl = 0.0f, wr = 0.0f;
        for (std::size_t i = 0; i < combL_.size(); ++i) {
            wl += combL_[i].process(input, feedback_, damp_);
            wr += combR_[i].process(input, feedback_, damp_);
        }
        for (std::size_t i = 0; i < allL_.size(); ++i) {
            wl = allL_[i].process(wl);
            wr = allR_[i].process(wr);
        }
        out[2 * f] = l * dry + wl * wet;
        out[2 * f + 1] = r * dry + wr * wet;
    }
}

} // namespace obskur::audio
