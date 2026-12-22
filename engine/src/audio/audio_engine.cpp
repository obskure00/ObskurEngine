#include "audio/audio_engine.hpp"

#include "audio/reverb.hpp"

#include "core/log.hpp"
#include "core/spsc_queue.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <unordered_map>

namespace obskur::audio {

glm::vec3 audioSpace(glm::vec3 world) {
    return {world.x - world.y, world.z, (world.x + world.y) * 0.5f};
}

float muffleCutoff(float muffle) {
    return 20000.0f * std::pow(600.0f / 20000.0f, std::clamp(muffle, 0.0f, 1.0f));
}

namespace {

constexpr std::size_t kQueueSize = 1024;

// One playing sound: its encoded bytes, the decoder reading them and the sound mixing the
// decoder. miniaudio keeps pointers to all three, so a voice never moves.
struct Voice {
    Bytes data;
    ma_decoder decoder{};
    ma_sound sound{};
    bool decoderReady = false;
    bool soundReady = false;
    bool loop = false;

    ~Voice() {
        if (soundReady) ma_sound_uninit(&sound);
        if (decoderReady) ma_decoder_uninit(&decoder);
    }
};

// The reverb as a miniaudio node: one stereo input, one stereo output. Its parameters are set
// from the owning thread and read by the mixer at the start of each block.
struct ReverbNode {
    ma_node_base base{}; // first: miniaudio sees a ma_node*
    Freeverb reverb;
    std::atomic<float> mix{0.0f};
    std::atomic<float> room{0.5f};
    std::atomic<float> damping{0.5f};
    explicit ReverbNode(std::uint32_t rate) : reverb(rate) {}
};

void processReverb(ma_node* node, const float** in, ma_uint32* inCount, float** out,
                   ma_uint32* outCount) {
    auto* r = reinterpret_cast<ReverbNode*>(node);
    r->reverb.setParams(r->mix.load(std::memory_order_relaxed),
                        r->room.load(std::memory_order_relaxed),
                        r->damping.load(std::memory_order_relaxed));
    const float* input = in != nullptr && inCount != nullptr && *inCount > 0 ? in[0] : nullptr;
    r->reverb.process(input, out[0], *outCount);
}

ma_node_vtable kReverbVtable = {processReverb, nullptr, 1, 1,
                                MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT};

} // namespace

struct AudioEngine::Impl {
    ma_engine engine{};
    std::array<ma_sound_group, scene::kAudioBusCount> buses{};
    bool device = false;
    SpscQueue<Command, kQueueSize> queue;
    std::atomic<VoiceId> nextVoice{1};
    std::unordered_map<VoiceId, std::unique_ptr<Voice>> voices;
    // Shared by send and pump. This flag only throttles diagnostics.
    // The queue itself synchronizes publication of commands.
    std::atomic_flag warnedFull{};
    // sfx and ambience → low-pass → reverb → endpoint (M9.2).
    ma_lpf_node lowpass{};
    std::unique_ptr<ReverbNode> reverb;
    bool chain = false;
    float muffle = 0.0f;
    bool engineReady = false;
    std::size_t busesReady = 0;

    ~Impl() {
        voices.clear();
        for (std::size_t i = 0; i < busesReady; ++i) ma_sound_group_uninit(&buses[i]);
        if (chain) {
            ma_lpf_node_uninit(&lowpass, nullptr);
            ma_node_uninit(&reverb->base, nullptr);
        }
        if (engineReady) ma_engine_uninit(&engine);
    }

    bool buildChain() {
        ma_node_graph* graph = ma_engine_get_node_graph(&engine);
        const ma_uint32 channels = ma_engine_get_channels(&engine);
        const ma_uint32 rate = ma_engine_get_sample_rate(&engine);
        reverb = std::make_unique<ReverbNode>(rate);
        ma_node_config config = ma_node_config_init();
        config.vtable = &kReverbVtable;
        config.pInputChannels = &channels;
        config.pOutputChannels = &channels;
        if (ma_node_init(graph, &config, nullptr, &reverb->base) != MA_SUCCESS) return false;
        const ma_lpf_node_config lpf =
            ma_lpf_node_config_init(channels, rate, muffleCutoff(0.0f), 2);
        if (ma_lpf_node_init(graph, &lpf, nullptr, &lowpass) != MA_SUCCESS) {
            ma_node_uninit(&reverb->base, nullptr);
            return false;
        }
        chain = true;
        ma_node_attach_output_bus(&reverb->base, 0, ma_engine_get_endpoint(&engine), 0);
        ma_node_attach_output_bus(&lowpass, 0, &reverb->base, 0);
        for (const scene::AudioBus b : {scene::AudioBus::Sfx, scene::AudioBus::Ambience})
            ma_node_attach_output_bus(bus(b), 0, &lowpass, 0);
        return true;
    }

    void setMuffle(float m) {
        muffle = std::clamp(m, 0.0f, 1.0f);
        if (!chain) return;
        const ma_lpf_config config =
            ma_lpf_config_init(ma_format_f32, ma_engine_get_channels(&engine),
                               ma_engine_get_sample_rate(&engine), muffleCutoff(muffle), 2);
        ma_lpf_node_reinit(&config, &lowpass);
    }

    ma_sound_group* bus(scene::AudioBus b) {
        const auto i = static_cast<std::size_t>(b);
        return i < buses.size() ? &buses[i] : &buses[0];
    }

    void apply(const Play& c) {
        if (c.voice == kNoVoice || !c.data || c.data->empty()) return;
        auto v = std::make_unique<Voice>();
        v->data = c.data;
        v->loop = c.loop;
        const ma_decoder_config config =
            ma_decoder_config_init(ma_format_f32, 0, ma_engine_get_sample_rate(&engine));
        if (ma_decoder_init_memory(v->data->data(), v->data->size(), &config, &v->decoder) !=
            MA_SUCCESS) {
            log::warn("audio: cannot decode a sound ({} bytes)", c.data->size());
            return;
        }
        v->decoderReady = true;
        const ma_uint32 flags =
            c.spatial ? 0u : static_cast<ma_uint32>(MA_SOUND_FLAG_NO_SPATIALIZATION);
        if (ma_sound_init_from_data_source(&engine, &v->decoder, flags, bus(c.bus), &v->sound) !=
            MA_SUCCESS) {
            log::warn("audio: cannot start a sound");
            return;
        }
        v->soundReady = true;
        ma_sound_set_looping(&v->sound, c.loop ? MA_TRUE : MA_FALSE);
        ma_sound_set_volume(&v->sound, std::max(c.volume, 0.0f));
        ma_sound_set_pitch(&v->sound, std::max(c.pitch, 0.01f));
        if (c.spatial) {
            ma_sound_set_attenuation_model(&v->sound, ma_attenuation_model_linear);
            ma_sound_set_min_distance(&v->sound, std::max(c.minDistance, 0.0f));
            ma_sound_set_max_distance(&v->sound, std::max(c.maxDistance, c.minDistance + 1.0f));
            const glm::vec3 p = audioSpace(c.position);
            ma_sound_set_position(&v->sound, p.x, p.y, p.z);
        }
        ma_sound_start(&v->sound);
        voices[c.voice] = std::move(v);
    }

    Voice* find(VoiceId id) {
        const auto it = voices.find(id);
        return it == voices.end() ? nullptr : it->second.get();
    }

    void apply(const Command& command) {
        std::visit(
            [this](const auto& c) {
                using T = std::decay_t<decltype(c)>;
                if constexpr (std::is_same_v<T, Play>) {
                    apply(c);
                } else if constexpr (std::is_same_v<T, Stop>) {
                    voices.erase(c.voice);
                } else if constexpr (std::is_same_v<T, Move>) {
                    if (Voice* v = find(c.voice)) {
                        const glm::vec3 p = audioSpace(c.position);
                        ma_sound_set_position(&v->sound, p.x, p.y, p.z);
                    }
                } else if constexpr (std::is_same_v<T, SetVoiceVolume>) {
                    if (Voice* v = find(c.voice)) ma_sound_set_volume(&v->sound, c.volume);
                } else if constexpr (std::is_same_v<T, SetBusVolume>) {
                    ma_sound_group_set_volume(bus(c.bus), std::max(c.volume, 0.0f));
                } else if constexpr (std::is_same_v<T, SetMasterVolume>) {
                    ma_engine_set_volume(&engine, std::max(c.volume, 0.0f));
                } else if constexpr (std::is_same_v<T, SetMuffle>) {
                    setMuffle(c.muffle);
                } else if constexpr (std::is_same_v<T, SetReverb>) {
                    if (reverb) {
                        reverb->mix.store(std::clamp(c.mix, 0.0f, 1.0f));
                        reverb->room.store(c.room);
                        reverb->damping.store(c.damping);
                    }
                } else if constexpr (std::is_same_v<T, SetListener>) {
                    const glm::vec3 p = audioSpace(c.position);
                    ma_engine_listener_set_position(&engine, 0, p.x, p.y, p.z);
                }
            },
            command);
    }
};

AudioEngine::AudioEngine(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
AudioEngine::~AudioEngine() = default;

std::unique_ptr<AudioEngine> AudioEngine::create(const EngineOptions& options) {
    auto impl = std::make_unique<Impl>();
    const auto init = [&](bool device) {
        ma_engine_config config = ma_engine_config_init();
        config.channels = options.channels;
        config.sampleRate = options.sampleRate;
        config.listenerCount = 1;
        config.noDevice = device ? MA_FALSE : MA_TRUE;
        impl->engineReady = ma_engine_init(&config, &impl->engine) == MA_SUCCESS;
        return impl->engineReady;
    };
    impl->device = options.device && init(true);
    if (!impl->device) {
        if (options.device) log::warn("audio: no output device; running silent");
        if (!init(false)) {
            log::error("audio: miniaudio failed to start");
            return nullptr;
        }
    }
    for (ma_sound_group& g : impl->buses) {
        if (ma_sound_group_init(&impl->engine, 0, nullptr, &g) != MA_SUCCESS) {
            log::error("audio: cannot create the buses");
            return nullptr;
        }
        ++impl->busesReady;
    }
    if (!impl->buildChain()) log::warn("audio: no low-pass and reverb on the buses");
    // The listener faces up the screen (−z) with y up (audioSpace).
    ma_engine_listener_set_direction(&impl->engine, 0, 0.0f, 0.0f, -1.0f);
    ma_engine_listener_set_world_up(&impl->engine, 0, 0.0f, 1.0f, 0.0f);
    log::info("audio: miniaudio {} ({} Hz, {} channels{})", MA_VERSION_STRING,
              ma_engine_get_sample_rate(&impl->engine), ma_engine_get_channels(&impl->engine),
              impl->device ? "" : ", no device");
    return std::unique_ptr<AudioEngine>(new AudioEngine(std::move(impl)));
}

bool AudioEngine::hasDevice() const {
    return impl_->device;
}
std::uint32_t AudioEngine::sampleRate() const {
    return ma_engine_get_sample_rate(&impl_->engine);
}
std::uint32_t AudioEngine::channels() const {
    return ma_engine_get_channels(&impl_->engine);
}

VoiceId AudioEngine::newVoice() {
    VoiceId id = impl_->nextVoice.fetch_add(1, std::memory_order_relaxed);
    if (id == kNoVoice) id = impl_->nextVoice.fetch_add(1, std::memory_order_relaxed);
    return id;
}

bool AudioEngine::send(Command command) {
    if (impl_->queue.push(std::move(command))) return true;
    if (!impl_->warnedFull.test_and_set(std::memory_order_relaxed)) {
        log::warn("audio: the command queue is full; dropping commands");
    }
    return false;
}

std::size_t AudioEngine::pump() {
    std::size_t applied = 0;
    while (auto command = impl_->queue.pop()) {
        impl_->apply(*command);
        ++applied;
    }
    impl_->warnedFull.clear(std::memory_order_relaxed);
    std::erase_if(impl_->voices, [](const auto& entry) {
        const Voice& v = *entry.second;
        return !v.loop && v.soundReady && ma_sound_at_end(&v.sound);
    });
    return applied;
}

float AudioEngine::muffle() const {
    return impl_->muffle;
}
float AudioEngine::reverbMix() const {
    return impl_->reverb ? impl_->reverb->mix.load(std::memory_order_relaxed) : 0.0f;
}

std::size_t AudioEngine::voiceCount() const {
    return impl_->voices.size();
}

bool AudioEngine::playing(VoiceId voice) const {
    const auto it = impl_->voices.find(voice);
    return it != impl_->voices.end() && it->second->soundReady &&
           !ma_sound_at_end(&it->second->sound);
}

std::size_t AudioEngine::render(std::span<float> out) {
    if (impl_->device) return 0;
    const ma_uint32 channels = ma_engine_get_channels(&impl_->engine);
    const ma_uint64 frames = out.size() / channels;
    ma_uint64 read = 0;
    if (ma_engine_read_pcm_frames(&impl_->engine, out.data(), frames, &read) != MA_SUCCESS)
        return 0;
    return static_cast<std::size_t>(read);
}

} // namespace obskur::audio
