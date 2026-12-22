// The audio engine and AudioSource playback (roadmap M9.1, ARCHITECTURE.md §11), heard headless:
// the engine runs without an output device and the tests mix frames themselves.

#include "audio/audio_engine.hpp"
#include "audio/audio_system.hpp"
#include "core/log.hpp"
#include "sim/assets/sound.hpp"
#include "sim/scene/audio_source.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <numbers>
#include <thread>
#include <vector>

using namespace obskur;
using audio::AudioEngine;

namespace {

// A mono 16-bit WAV file of a sine tone.
std::vector<std::uint8_t> toneWav(float seconds, float hz = 440.0f, std::uint32_t rate = 48000) {
    const auto frames = static_cast<std::uint32_t>(seconds * float(rate));
    std::vector<std::uint8_t> out;
    const auto put32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    const auto put16 = [&](std::uint16_t v) {
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    const auto tag = [&](const char* s) { out.insert(out.end(), s, s + 4); };
    tag("RIFF");
    put32(36 + frames * 2);
    tag("WAVE");
    tag("fmt ");
    put32(16);
    put16(1); // PCM
    put16(1); // mono
    put32(rate);
    put32(rate * 2);
    put16(2);
    put16(16);
    tag("data");
    put32(frames * 2);
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double s = 0.5 * std::sin(2.0 * std::numbers::pi * hz * double(i) / double(rate));
        put16(static_cast<std::uint16_t>(static_cast<std::int16_t>(s * 32767.0)));
    }
    return out;
}

audio::Bytes bytes(std::vector<std::uint8_t> v) {
    return std::make_shared<const std::vector<std::uint8_t>>(std::move(v));
}

struct Levels {
    double left = 0.0;
    double right = 0.0;
};

// The RMS of each channel over the next `frames` frames.
Levels listen(AudioEngine& engine, std::size_t frames = 4800) {
    std::vector<float> buffer(frames * 2);
    const std::size_t got = engine.render(buffer);
    double l = 0.0, r = 0.0;
    for (std::size_t i = 0; i < got; ++i) {
        l += double(buffer[2 * i]) * buffer[2 * i];
        r += double(buffer[2 * i + 1]) * buffer[2 * i + 1];
    }
    const double n = got > 0 ? double(got) : 1.0;
    return {std::sqrt(l / n), std::sqrt(r / n)};
}

std::unique_ptr<AudioEngine> headless() {
    auto engine = AudioEngine::create({.device = false});
    REQUIRE(engine != nullptr);
    CHECK_FALSE(engine->hasDevice());
    REQUIRE(engine->channels() == 2);
    return engine;
}

} // namespace

TEST_CASE("audio: world positions map to screen-aligned audio space") {
    // A point right of the listener on screen (x − y > 0) lies on +x; lower on screen on +z.
    CHECK(audio::audioSpace({64.0f, -64.0f, 0.0f}).x > 0.0f);
    CHECK(audio::audioSpace({-64.0f, 64.0f, 0.0f}).x < 0.0f);
    CHECK(audio::audioSpace({32.0f, 32.0f, 0.0f}).z > 0.0f);
    CHECK(audio::audioSpace({0.0f, 0.0f, 12.0f}).y == 12.0f);
}

TEST_CASE("audio: a voice sounds on its bus and bus and master volumes silence it") {
    auto engine = headless();
    const audio::VoiceId voice = engine->newVoice();
    CHECK(engine->send(audio::Play{.voice = voice, .data = bytes(toneWav(1.0f)), .loop = true}));
    CHECK(engine->pump() == 1);
    CHECK(engine->voiceCount() == 1);
    CHECK(engine->playing(voice));
    const Levels on = listen(*engine);
    CHECK(on.left > 0.1);
    CHECK(on.right > 0.1);

    engine->send(audio::SetBusVolume{scene::AudioBus::Sfx, 0.0f});
    engine->pump();
    listen(*engine, 960); // let any fade settle
    CHECK(listen(*engine).left < 1e-4);
    engine->send(audio::SetBusVolume{scene::AudioBus::Sfx, 1.0f});
    engine->send(audio::SetMasterVolume{0.0f});
    engine->pump();
    listen(*engine, 960);
    CHECK(listen(*engine).left < 1e-4);
    engine->send(audio::SetMasterVolume{1.0f});
    engine->send(audio::SetBusVolume{scene::AudioBus::Music, 0.0f}); // another bus: no effect
    engine->pump();
    listen(*engine, 960);
    CHECK(listen(*engine).left > 0.1);

    engine->send(audio::Stop{voice});
    engine->pump();
    CHECK(engine->voiceCount() == 0);
    CHECK_FALSE(engine->playing(voice));
}

TEST_CASE("audio: spatial voices pan with their side of the screen and fade with distance") {
    auto engine = headless();
    engine->send(audio::SetListener{{0.0f, 0.0f, 0.0f}});
    const audio::VoiceId voice = engine->newVoice();
    engine->send(audio::Play{.voice = voice,
                             .data = bytes(toneWav(1.0f)),
                             .loop = true,
                             .spatial = true,
                             .position = {48.0f, -48.0f, 0.0f}, // right on screen
                             .minDistance = 16.0f,
                             .maxDistance = 400.0f});
    engine->pump();
    listen(*engine, 2400);
    const Levels right = listen(*engine);
    CHECK(right.right > right.left * 1.5);

    engine->send(audio::Move{voice, {-48.0f, 48.0f, 0.0f}}); // left on screen
    engine->pump();
    listen(*engine, 2400);
    const Levels left = listen(*engine);
    CHECK(left.left > left.right * 1.5);

    engine->send(audio::Move{voice, {400.0f, 400.0f, 0.0f}}); // past maxDistance
    engine->pump();
    listen(*engine, 2400);
    const Levels far = listen(*engine);
    CHECK(far.left + far.right < 0.25 * (left.left + left.right));
}

TEST_CASE("audio: one-shot voices are released when they end; bad data plays nothing") {
    auto engine = headless();
    const audio::VoiceId shot = engine->newVoice();
    engine->send(audio::Play{.voice = shot, .data = bytes(toneWav(0.05f))});
    engine->send(audio::Play{.voice = engine->newVoice(), .data = bytes({1, 2, 3, 4})});
    engine->send(audio::Play{.voice = engine->newVoice(), .data = nullptr});
    engine->pump();
    CHECK(engine->voiceCount() == 1);
    listen(*engine, 9600); // 0.2 s
    engine->pump();
    CHECK(engine->voiceCount() == 0);
    CHECK_FALSE(engine->playing(shot));
}

TEST_CASE("audio: the system starts, moves and stops the scene's AudioSources") {
    auto engine = headless();
    audio::AudioSystem system(*engine);
    assets::AssetManager assets({.workers = 0});
    auto tone = assets.add("sounds/tone.wav", assets::SoundFile{toneWav(1.0f)});
    scene::Scene scene;
    entt::registry& reg = scene.registry();

    const entt::entity river = reg.create();
    reg.emplace<scene::Transform>(river, 64.0f, -64.0f, 0.0f);
    reg.emplace<scene::AudioSource>(
        river,
        scene::AudioSource{.sound = tone.id(), .bus = scene::AudioBus::Ambience, .loop = true});
    const entt::entity loading = reg.create(); // no asset yet: waits
    reg.emplace<scene::AudioSource>(loading, scene::AudioSource{.sound = 12345u});

    system.sync(reg, assets, {0.0f, 0.0f, 0.0f});
    engine->pump();
    CHECK(engine->voiceCount() == 1);
    listen(*engine, 2400);
    const Levels heard = listen(*engine);
    CHECK(heard.right > heard.left); // right of the listener

    // Moving the listener far to the right puts the river on the left.
    reg.get<scene::Transform>(river) = {64.0f, -64.0f, 0.0f};
    system.sync(reg, assets, {128.0f, -128.0f, 0.0f});
    engine->pump();
    listen(*engine, 2400);
    const Levels moved = listen(*engine);
    CHECK(moved.left > moved.right);

    // playing = false stops it; true again restarts it.
    reg.get<scene::AudioSource>(river).playing = false;
    system.sync(reg, assets, {0.0f, 0.0f, 0.0f});
    engine->pump();
    CHECK(engine->voiceCount() == 0);
    reg.get<scene::AudioSource>(river).playing = true;
    system.sync(reg, assets, {0.0f, 0.0f, 0.0f});
    engine->pump();
    CHECK(engine->voiceCount() == 1);

    // The entity going stops its voice.
    reg.destroy(river);
    system.sync(reg, assets, {0.0f, 0.0f, 0.0f});
    engine->pump();
    CHECK(engine->voiceCount() == 0);
    CHECK(system.trackedCount() == 0);
}

TEST_CASE("audio: sound paths and the SoundFile asset") {
    CHECK(assets::isSoundPath("a/b/river.wav"));
    CHECK(assets::isSoundPath("MUSIC.OGG"));
    CHECK(assets::isSoundPath("x.flac"));
    CHECK(assets::isSoundPath("x.mp3"));
    CHECK_FALSE(assets::isSoundPath("x.png"));
    CHECK_FALSE(assets::isSoundPath("wav"));
}

TEST_CASE("audio: full command queue warns once until the next pump") {
    auto engine = headless();
    for (int round = 0; round < 2; ++round) {
        const auto start = log::lastSeq();
        std::size_t queued = 0;
        while (queued < 65536 && engine->send(audio::Command{})) ++queued;
        REQUIRE(queued > 0);
        REQUIRE(queued < 65536);
        CHECK_FALSE(engine->send(audio::Command{}));
        CHECK_FALSE(engine->send(audio::Command{}));
        const auto entries = log::history(start);
        REQUIRE(entries.size() == 1);
        CHECK(entries.front().level == log::Level::Warn);
        CHECK(entries.front().text.find("command queue is full") != std::string::npos);
        CHECK(engine->pump() == queued);
        CHECK(engine->pump() == 0);
    }
}

TEST_CASE("audio: the owner can drain after the producer fills the queue") {
    auto engine = headless();
    std::atomic<bool> full{false};
    std::size_t sent = 0;
    std::thread producer([&] {
        while (sent < 65536 && engine->send(audio::Command{})) ++sent;
        full.store(true, std::memory_order_release);
        // Retry concurrently with the drain. Either result is legal.
        if (engine->send(audio::Command{})) ++sent;
    });
    while (!full.load(std::memory_order_acquire)) std::this_thread::yield();
    auto received = engine->pump();
    producer.join();
    received += engine->pump();
    CHECK(sent > 0);
    CHECK(sent < 65536);
    CHECK(received == sent);
    CHECK(engine->pump() == 0);
}

TEST_CASE("audio: the producer can send while the owner drains the command queue") {
    auto engine = headless();
    std::atomic<bool> done{false};
    std::size_t sent = 0;
    std::thread producer([&] {
        for (int i = 0; i < 20000; ++i)
            if (engine->send(audio::Command{})) ++sent;
        done.store(true, std::memory_order_release);
    });
    std::size_t received = 0;
    while (!done.load(std::memory_order_acquire)) {
        received += engine->pump();
        std::this_thread::yield();
    }
    producer.join();
    received += engine->pump();
    CHECK(sent > 0);
    CHECK(sent == received);
}
