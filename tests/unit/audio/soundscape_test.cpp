// Music, ambience and reverb (roadmap M9.2, ARCHITECTURE.md §11): the reverb on its own, the
// engine's muffle and reverb heard headless, the zone mix of text fields, and the soundscape
// crossfading beds between zones and music in time.

#include "audio/audio_engine.hpp"
#include "audio/reverb.hpp"
#include "audio/soundscape.hpp"
#include "sim/assets/sound.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/zones.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace obskur;

namespace {

std::vector<std::uint8_t> toneWav(float seconds, float hz, std::uint32_t rate = 48000) {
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
    put16(1);
    put16(1);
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

double rms(audio::AudioEngine& engine, std::size_t frames = 4800) {
    std::vector<float> buffer(frames * 2);
    const std::size_t got = engine.render(buffer);
    double sum = 0.0;
    for (std::size_t i = 0; i < got * 2; ++i) sum += double(buffer[i]) * buffer[i];
    return got > 0 ? std::sqrt(sum / double(got * 2)) : 0.0;
}

double energy(const std::vector<float>& v, std::size_t from, std::size_t to) {
    double sum = 0.0;
    for (std::size_t i = from; i < to && i < v.size(); ++i) sum += double(v[i]) * v[i];
    return sum;
}

scene::Zone square(float x0, float y0, float size, float fade, std::string env) {
    scene::Zone z;
    z.polygon = {{x0, y0}, {x0 + size, y0}, {x0 + size, y0 + size}, {x0, y0 + size}};
    z.fade = fade;
    z.environment = std::move(env);
    return z;
}

// Puts the scene's focus (no followed entity: the ground under the view centre) at world p.
void focus(scene::Scene& scene, glm::vec2 p) {
    scene.setViewCentre({p.x - p.y, (p.x + p.y) * 0.5f});
}

} // namespace

TEST_CASE("reverb: dry passes through; wet leaves a tail that grows with the room") {
    std::vector<float> impulse(2 * 48000, 0.0f);
    impulse[0] = impulse[1] = 1.0f;

    audio::Freeverb dry(48000);
    std::vector<float> out(impulse.size());
    dry.process(impulse.data(), out.data(), impulse.size() / 2);
    CHECK(out == impulse);

    const auto tail = [&](float room) {
        audio::Freeverb wet(48000);
        wet.setParams(0.5f, room, 0.5f);
        std::vector<float> o(impulse.size());
        wet.process(impulse.data(), o.data(), impulse.size() / 2);
        return energy(o, 2 * 4800, 2 * 48000); // after 0.1 s
    };
    const double small = tail(0.1f);
    const double large = tail(0.9f);
    CHECK(small > 1e-6);
    CHECK(large > small * 2.0);

    // Silence in (null input) keeps the tail ringing out.
    audio::Freeverb ring(48000);
    ring.setParams(0.5f, 0.8f, 0.5f);
    std::vector<float> o(impulse.size());
    ring.process(impulse.data(), o.data(), 4800);
    ring.process(nullptr, o.data(), 4800);
    CHECK(energy(o, 0, 2 * 4800) > 0.0);
}

TEST_CASE("audio: muffle low-passes the sfx bus; reverb keeps sound after a voice stops") {
    CHECK(audio::muffleCutoff(0.0f) == doctest::Approx(20000.0f));
    CHECK(audio::muffleCutoff(1.0f) == doctest::Approx(600.0f));
    CHECK(audio::muffleCutoff(0.5f) < audio::muffleCutoff(0.25f));

    auto engine = audio::AudioEngine::create({.device = false});
    REQUIRE(engine);
    const auto bright = std::make_shared<const std::vector<std::uint8_t>>(toneWav(1.0f, 6000.0f));
    const audio::VoiceId v = engine->newVoice();
    engine->send(audio::Play{.voice = v, .data = bright, .loop = true});
    engine->pump();
    rms(*engine, 2400);
    const double open = rms(*engine);
    engine->send(audio::SetMuffle{1.0f});
    engine->pump();
    rms(*engine, 2400);
    const double muffled = rms(*engine);
    CHECK(engine->muffle() == 1.0f);
    CHECK(muffled < open * 0.2);
    // Music skips the low-pass.
    engine->send(audio::Stop{v});
    const audio::VoiceId m = engine->newVoice();
    engine->send(
        audio::Play{.voice = m, .data = bright, .bus = scene::AudioBus::Music, .loop = true});
    engine->pump();
    rms(*engine, 2400);
    CHECK(rms(*engine) > open * 0.8);
    engine->send(audio::Stop{m});
    engine->send(audio::SetMuffle{0.0f});

    // Reverb: after a short sound stops, the tail is still heard; without it, silence.
    const auto blip = std::make_shared<const std::vector<std::uint8_t>>(toneWav(0.05f, 440.0f));
    const auto after = [&](float mix) {
        engine->send(audio::SetReverb{mix, 0.8f, 0.3f});
        engine->send(audio::Play{.voice = engine->newVoice(), .data = blip});
        engine->pump();
        rms(*engine, 4800); // the blip (0.05 s) and a little after
        return rms(*engine, 4800);
    };
    CHECK(after(0.0f) < 1e-4);
    CHECK(after(0.6f) > 1e-3);
    CHECK(engine->reverbMix() == doctest::Approx(0.6f));
}

TEST_CASE("zones: a text field's mix crossfades by zone weight") {
    scene::Environment base;
    base.ambience = "forest.wav";
    const std::vector<scene::Zone> zones{
        square(0.0f, 0.0f, 100.0f, 40.0f, R"({"ambience": "court.wav"})"),
        square(500.0f, 0.0f, 100.0f, 0.0f, R"({"fogDensity": 0.5})")};
    const auto weightOf = [](const std::vector<scene::MixEntry>& mix, std::string_view v) {
        for (const auto& m : mix)
            if (m.value == v) return m.weight;
        return 0.0f;
    };
    const auto outside = scene::zonedMix(base, zones, {-10.0f, 50.0f}, "ambience");
    REQUIRE(outside.size() == 1);
    CHECK(weightOf(outside, "forest.wav") == 1.0f);
    const auto edge = scene::zonedMix(base, zones, {20.0f, 50.0f}, "ambience");
    CHECK(weightOf(edge, "court.wav") > 0.0f);
    CHECK(weightOf(edge, "court.wav") < 1.0f);
    CHECK(weightOf(edge, "forest.wav") + weightOf(edge, "court.wav") == doctest::Approx(1.0f));
    const auto centre = scene::zonedMix(base, zones, {50.0f, 50.0f}, "ambience");
    CHECK(weightOf(centre, "court.wav") == 1.0f);
    // A zone that does not set the field leaves the mix alone.
    const auto other = scene::zonedMix(base, zones, {550.0f, 50.0f}, "ambience");
    CHECK(weightOf(other, "forest.wav") == 1.0f);
}

TEST_CASE("soundscape: beds crossfade between zones; music fades in time; reverb follows") {
    auto engine = audio::AudioEngine::create({.device = false});
    REQUIRE(engine);
    assets::AssetManager assets({.workers = 0});
    auto forest = assets.add("forest.wav", assets::SoundFile{toneWav(1.0f, 300.0f)});
    auto court = assets.add("court.wav", assets::SoundFile{toneWav(1.0f, 500.0f)});
    auto themeA = assets.add("a.wav", assets::SoundFile{toneWav(1.0f, 200.0f)});
    auto themeB = assets.add("b.wav", assets::SoundFile{toneWav(1.0f, 250.0f)});

    scene::Scene scene;
    scene.environment().ambience = "forest.wav";
    scene.environment().music = "a.wav";
    scene.environment().musicFade = 1.0f;
    scene.setZones({square(0.0f, 0.0f, 100.0f, 40.0f,
                           R"({"ambience": "court.wav", "music": "b.wav", "reverb": 0.4})")});
    audio::Soundscape sounds(*engine);
    const auto run = [&](glm::vec2 at, int frames) {
        focus(scene, at);
        scene.updateZones();
        for (int i = 0; i < frames; ++i) {
            sounds.update(scene, assets, 1.0f / 60.0f);
            engine->pump();
        }
    };

    run({-20.0f, 50.0f}, 90); // outside: the forest bed and theme A (faded in over 1 s)
    CHECK(sounds.bedVolume("forest.wav") == doctest::Approx(1.0f));
    CHECK(sounds.bedVolume("court.wav") == 0.0f);
    CHECK(sounds.music() == "a.wav");
    CHECK(engine->reverbMix() == 0.0f);

    run({25.0f, 50.0f}, 30); // part way in: both beds, partly
    const float f = sounds.bedVolume("forest.wav");
    const float c = sounds.bedVolume("court.wav");
    CHECK(f > 0.05f);
    CHECK(c > 0.05f);
    CHECK(f + c == doctest::Approx(1.0f).epsilon(0.02));
    CHECK(engine->reverbMix() > 0.0f);
    CHECK(engine->reverbMix() < 0.4f);
    CHECK(sounds.music() == "b.wav"); // the zone's track is the strongest now (> 1/2)

    // The music crossfades over musicFade (1 s): both tracks sound for a while, then one.
    run({25.0f, 50.0f}, 10);
    CHECK(sounds.tracksSounding() == 2);
    run({50.0f, 50.0f}, 90);
    CHECK(sounds.tracksSounding() == 1);
    CHECK(sounds.bedVolume("court.wav") == doctest::Approx(1.0f));
    CHECK(sounds.bedVolume("forest.wav") == 0.0f);
    CHECK(sounds.beds() == 1); // the silent bed was stopped
    CHECK(engine->reverbMix() == doctest::Approx(0.4f));

    sounds.clear();
    engine->pump();
    CHECK(engine->voiceCount() == 0);
}
