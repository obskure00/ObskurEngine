// demo_m8 (roadmap M8.8): the M8 showcase, a forest and a river at dusk, and the dusk courtyard
// of the reference look (ARCHITECTURE.md §1.2). The map (assets/maps/demo_m8, written by
// make_demo_m8.py) holds the terrain, the river's water tiles, the ground cover, the trees,
// stones, pots, the chapel walls and the fences, the torch's light and three zones. The demo adds
// what needs code: the glowing tree with its emissive blossoms, the torch flame, fireflies, the
// far tree line and the water's palette cycle.
//
// The zones blend the `dusk` preset as the hero walks: the forest is darker and greener, with
// fog and falling leaves; the courtyard fades in a warm grading LUT and bloom; the river adds
// low fog and wet banks.
//
//   demo_m8 [--assets DIR] [--autopilot --frames N] [--hour H] [--shot FILE [--at X Y]]
//
// --shot FILE (with --capture-frames) puts the hero in the courtyard (or at cell X, Y), saves
// the 40th frame at 240 × 135 as a PNG and quits. docs/images/dusk_courtyard.png is
// `demo_m8 --capture-frames --shot dusk_courtyard.png`. --autopilot walks the hero from the forest
// into the courtyard and logs "demo_m8: acceptance ok" when the zone blend took the grading from
// the forest's to the courtyard's in small steps, the river and torch sounds play, and the
// ambience beds and reverb crossfade with the zones under the music (CI runs it).

#include <obskur/obskur.hpp>

#include <SDL3/SDL_events.h>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "sim/anim/animator.hpp"
#include "sim/assets/image.hpp"
#include "sim/assets/sound.hpp"
#include "sim/fx/palette.hpp"
#include "sim/fx/weather.hpp"
#include "sim/particles/particles.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/audio_source.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tiled_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using obskur::Engine;
using obskur::anim::Animator;
using obskur::assets::Image;
using obskur::scene::PlayerControl;
using obskur::scene::Transform;

constexpr const char* kMap = "maps/demo_m8/demo_m8.tmj";
constexpr const char* kPrefabs = "maps/demo_m8/prefabs";
constexpr const char* kRiverSound = "maps/demo_m8/sounds/river.wav";
constexpr const char* kTorchSound = "maps/demo_m8/sounds/torch.wav";
constexpr const char* kMusic = "maps/demo_m8/sounds/music.wav";
constexpr const char* kForestBed = "maps/demo_m8/sounds/forest.wav";
constexpr const char* kCourtyardBed = "maps/demo_m8/sounds/courtyard.wav";
constexpr const char* kPreset = "environments/dusk.json";
constexpr std::uint16_t kPadLeftX = 0;
constexpr std::uint16_t kPadLeftY = 1;
constexpr float kHour = 17.9f;
constexpr float kLanternHeight = 18.0f;
constexpr int kShotFrame = 40;
// Where the autopilot starts (deep in the forest) and walks to, in world units.
constexpr glm::vec2 kForest{18.0f * 16.0f, 9.0f * 16.0f};
constexpr glm::vec2 kWaypoints[] = {{17.6f * 16.0f, 15.0f * 16.0f},
                                    {17.4f * 16.0f, 19.8f * 16.0f},
                                    {13.0f * 16.0f, 19.8f * 16.0f},
                                    {12.5f * 16.0f, 21.5f * 16.0f}};
// Where --shot puts the hero: in the courtyard, by the glowing tree.
constexpr glm::vec2 kShotSpot{11.5f * 16.0f, 21.5f * 16.0f};
// The water tile's ripple colours (make_demo_m8.py WATER_KEYS): palette cycle 1, unless the
// map names its own.
constexpr glm::u8vec3 kWaterKeys[] = {{38, 70, 92}, {52, 92, 112}, {78, 124, 140}};

void heroAnimation(obskur::scene::SystemContext& ctx) {
    for (auto [e, control, body, animator] :
         ctx.registry.view<const PlayerControl, const obskur::physics::Body, Animator>().each()) {
        const bool walking = control.moving && body.onGround;
        animator.play(walking ? "walk" : "idle", obskur::anim::directionOf(control.facing));
    }
}

// A pool of light, w × w/2, its alpha falling off in four steps.
Image lightPool(int w) {
    const int h = w / 2;
    Image image(w, h, {0, 0, 0, 0});
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float dx = (float(x) + 0.5f - float(w) / 2.0f) / (float(w) / 2.0f);
            const float dy = (float(y) + 0.5f - float(h) / 2.0f) / (float(h) / 2.0f);
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= 1.0f) continue;
            const int step = std::min(1 + static_cast<int>((1.0f - d) * 4.0f), 4);
            image.set(x, y, {255, 255, 255, static_cast<std::uint8_t>(step * 50)});
        }
    }
    return image;
}

// The glowing tree, 36 × 48: a twisted dark trunk and a wide crown of pale blossoms that glow,
// shaded toward the lower right.
Image glowTree(Image* emissive) {
    constexpr int w = 36, h = 48;
    Image image(w, h, {0, 0, 0, 0});
    *emissive = Image(w, h, {0, 0, 0, 0});
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
            const float dx = fx - 18.0f, dy = fy - 17.0f;
            const float lobe = 0.12f * std::sin(std::atan2(dy, dx) * 5.0f);
            const float r = dx * dx / 240.0f + dy * dy / 150.0f;
            const bool crown = r < 1.0f + lobe;
            const float bend = 1.5f * std::sin(fy * 0.22f);
            const bool trunk = y >= 24 && std::abs(dx - bend) < 1.6f + float(y - 24) * 0.07f;
            const bool root = y >= h - 2 && std::abs(dx) < 5.0f && (x + y) % 3 != 0;
            if (crown) {
                const unsigned hash = (unsigned(x) * 73856093u) ^ (unsigned(y) * 19349663u);
                const bool blossom = (hash >> 3) % 6 != 0;
                const float shade = (dx + dy) / 18.0f; // lower right is darker
                if (blossom) {
                    const glm::u8vec4 c = shade > 0.5f    ? glm::u8vec4{110, 132, 156, 255}
                                          : shade > -0.3f ? glm::u8vec4{156, 176, 198, 255}
                                                          : glm::u8vec4{196, 210, 224, 255};
                    image.set(x, y, c);
                    // Only some blossoms glow, so the crown keeps its shading.
                    if ((hash >> 7) % 3 == 0) {
                        emissive->set(x, y,
                                      shade > 0.5f ? glm::u8vec4{40, 64, 90, 0}
                                                   : glm::u8vec4{70, 100, 130, 0});
                    }
                } else {
                    image.set(x, y, {60, 80, 92, 255});
                }
            } else if (trunk || root) {
                image.set(x, y,
                          dx - bend < 0.0f ? glm::u8vec4{70, 58, 62, 255}
                                           : glm::u8vec4{44, 36, 42, 255});
            }
        }
    }
    return image;
}

// The far tree line, 128 × 44: dark crowns along the top of the frame.
Image treeLine() {
    Image image(128, 44, {0, 0, 0, 0});
    for (int x = 0; x < 128; ++x) {
        const double fx = double(x);
        const int bottom =
            24 + static_cast<int>(7.0 * std::sin(fx * 0.19) + 4.0 * std::sin(fx * 0.53 + 1.3) +
                                  2.0 * std::sin(fx * 1.7));
        for (int y = 0; y < std::clamp(bottom, 0, 44); ++y) {
            const bool edge = y >= bottom - 2;
            image.set(x, y, edge ? glm::u8vec4{22, 26, 32, 255} : glm::u8vec4{12, 14, 20, 255});
        }
    }
    return image;
}

struct Demo {
    bool autopilot = false;
    float hour = -1.0f;
    std::string shot;
    glm::vec2 shotSpot = kShotSpot;
    entt::entity hero = entt::null;
    entt::entity lantern = entt::null;
    std::size_t waypoint = 0;
    bool done = false;
    // The autopilot's record of the zoned environment.
    float startBlend = -1.0f;
    float startLeaves = 0.0f;
    float lastBlend = 0.0f;
    float lastAmbient = 0.0f;
    // ... and of the sound (M9.2): the beds' mix weights and the reverb along the walk.
    float startForestBed = -1.0f;
    float lastCourtBed = 0.0f;
    float lastReverb = 0.0f;
    float biggestBedStep = 0.0f;
    float biggestReverbStep = 0.0f;
    float biggestBlendStep = 0.0f;
    float biggestAmbientStep = 0.0f;
    std::size_t forestParticles = 0;

    glm::vec3 ground(const obskur::scene::Scene& scene, glm::vec2 at, float above) const {
        const glm::ivec2 cell{static_cast<int>(std::floor(at.x / 16.0f)),
                              static_cast<int>(std::floor(at.y / 16.0f))};
        const auto z = scene.map().contains(cell) ? obskur::world::surfaceZ(scene.map(), cell, at)
                                                  : std::nullopt;
        return {at, z.value_or(0.0f) + above};
    }

    void build(Engine& engine) {
        if (!engine.loadMap(kMap, {.prefabFolder = kPrefabs})) return;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        for (const entt::entity e : reg.view<PlayerControl>()) hero = e;
        if (hero == entt::null) {
            obskur::log::error("demo_m8: the map has no hero");
            return;
        }
        std::string error;
        if (!engine.loadEnvironment(kPreset, &error)) {
            obskur::log::error("demo_m8: {}", error);
            return;
        }
        obskur::scene::Environment& env = scene.environment();
        env.dayMinutes = 0.0f; // dusk holds still
        env.timeOfDay = hour >= 0.0f ? hour : kHour;
        // No low fog outside the forest: it would fill the river bed, 16 units below the banks,
        // with an even dither that hides the water.
        env.fogDensity = 0.0f;
        // Sound (M9.2): a calm loop over the whole map; the zones bring their beds and the
        // courtyard its stone reverb.
        env.music = kMusic;
        obskur::scene::applyCycle(env);

        // The river shimmers: its ripple colours rotate. The map property `waterCycle` lists the
        // keys ("#rrggbb ..."), `waterCycleSeconds` the step.
        const obskur::world::TiledMap* tiled = engine.tiledMap();
        obskur::fx::PaletteCycle water{.keys = {std::begin(kWaterKeys), std::end(kWaterKeys)},
                                       .stepSeconds = 0.3f};
        if (tiled != nullptr) {
            const std::string keys = obskur::world::propertyText(tiled->properties, "waterCycle");
            std::vector<glm::u8vec3> parsed;
            for (std::size_t at = keys.find('#'); at != std::string::npos && at + 7 <= keys.size();
                 at = keys.find('#', at + 1)) {
                const unsigned long v = std::strtoul(keys.substr(at + 1, 6).c_str(), nullptr, 16);
                parsed.push_back({static_cast<std::uint8_t>(v >> 16),
                                  static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)});
            }
            if (!parsed.empty()) water.keys = std::move(parsed);
            water.stepSeconds = static_cast<float>(
                obskur::world::propertyNumber(tiled->properties, "waterCycleSeconds", 0.3));
        }
        scene.palette().setCycle(1, water);

        // Sounds (M9.1): the river murmurs from three points along its bed (x ≈ 3.5 cells), so it
        // pans and swells as the hero walks beside it; the torch crackles (below).
        const auto riverSound = engine.assets().load<obskur::assets::SoundFile>(kRiverSound);
        const auto torchSound = engine.assets().load<obskur::assets::SoundFile>(kTorchSound);
        scene.holdAsset(riverSound);
        scene.holdAsset(torchSound);
        // Each plays the loop at its own pitch, so the three do not sound in step.
        for (const glm::vec2 spot : {glm::vec2{6.0f, 0.93f}, {16.0f, 1.0f}, {26.0f, 1.08f}}) {
            reg.emplace<obskur::scene::AudioSource>(
                scene.spawn(ground(scene, {3.5f * 16.0f, spot.x * 16.0f}, 0.0f)),
                obskur::scene::AudioSource{.sound = riverSound.id(),
                                           .bus = obskur::scene::AudioBus::Ambience,
                                           .volume = 0.7f,
                                           .pitch = spot.y,
                                           .loop = true,
                                           .minDistance = 24.0f,
                                           .maxDistance = 200.0f});
        }

        // The showcase pieces the map places but code builds.
        const std::uint32_t pool = engine.addSpriteImage("demo_m8/pool", lightPool(64));
        const std::uint32_t smallPool = engine.addSpriteImage("demo_m8/pool_small", lightPool(40));
        int pieces = 0;
        for (const obskur::world::MapObject* o :
             tiled != nullptr ? tiled->objectsIn("Showcase")
                              : std::vector<const obskur::world::MapObject*>{}) {
            const glm::vec2 at{o->pos.x, o->pos.y};
            if (o->cls == "GlowTree") {
                // Its blossoms bloom (emissive strength 1.5) and pool pale light on the grass.
                Image glow;
                const Image tree = glowTree(&glow);
                const entt::entity t = scene.spawn(ground(scene, at, 0.0f));
                reg.emplace<obskur::scene::Sprite>(
                    t, obskur::scene::Sprite{
                           .image = engine.addSpriteImage("demo_m8/glow_tree", tree, &glow),
                           .pivot = {18, 47},
                           .emissiveStrength = 1.0f,
                           .sway = 0.75f,
                           .reflect = true});
                reg.emplace<obskur::scene::LightSprite>(
                    t, obskur::scene::LightSprite{.image = pool,
                                                  .pivot = {32, 16},
                                                  .color = {170, 210, 255, 255},
                                                  .intensity = 0.55f});
                reg.emplace<obskur::scene::Light>(
                    scene.spawn(ground(scene, at, 26.0f)),
                    obskur::scene::Light{
                        .color = {180, 215, 255, 255}, .intensity = 0.7f, .radius = 56.0f});
                ++pieces;
            } else if (o->cls == "WallTorch") {
                // The flame on the chapel wall glows; the Lights layer's torch light flickers.
                Image flame(5, 9, {0, 0, 0, 0});
                Image glow(5, 9, {0, 0, 0, 0});
                const glm::ivec2 bracket[] = {{2, 4}, {2, 5}, {2, 6}, {2, 7},
                                              {2, 8}, {1, 4}, {3, 4}};
                for (const glm::ivec2 p : bracket) flame.set(p.x, p.y, {40, 34, 36, 255});
                const struct {
                    glm::ivec2 p;
                    glm::u8vec4 c;
                } fire[] = {{{2, 0}, {255, 220, 140, 255}}, {{1, 1}, {250, 170, 70, 255}},
                            {{2, 1}, {255, 230, 160, 255}}, {{3, 1}, {240, 140, 50, 255}},
                            {{1, 2}, {240, 140, 50, 255}},  {{2, 2}, {255, 190, 90, 255}},
                            {{3, 2}, {220, 110, 40, 255}},  {{2, 3}, {220, 110, 40, 255}}};
                for (const auto& f : fire) {
                    flame.set(f.p.x, f.p.y, f.c);
                    glow.set(f.p.x, f.p.y, {f.c.r, f.c.g, f.c.b, 0});
                }
                const entt::entity t =
                    scene.spawn(ground(scene, at + glm::vec2(0.0f, 1.0f), 16.0f));
                reg.emplace<obskur::scene::Sprite>(
                    t, obskur::scene::Sprite{
                           .image = engine.addSpriteImage("demo_m8/wall_torch", flame, &glow),
                           .pivot = {2, 8},
                           .emissiveStrength = 2.0f});
                // Its warm pool on the flagstones below.
                const entt::entity p =
                    scene.spawn(ground(scene, at + glm::vec2(0.0f, 12.0f), 0.0f));
                // It crackles: a spatial loop, heard within a few cells.
                reg.emplace<obskur::scene::AudioSource>(
                    t, obskur::scene::AudioSource{.sound = torchSound.id(),
                                                  .volume = 0.8f,
                                                  .loop = true,
                                                  .minDistance = 16.0f,
                                                  .maxDistance = 112.0f});
                reg.emplace<obskur::scene::LightSprite>(
                    p, obskur::scene::LightSprite{.image = smallPool,
                                                  .pivot = {20, 10},
                                                  .color = {255, 170, 90, 255},
                                                  .intensity = 0.35f,
                                                  .below = 3.0f,
                                                  .above = 3.0f});
                ++pieces;
            }
        }

        // Fireflies drifting at knee height around the view.
        obskur::scene::ParticleEmitter ff;
        ff.ambient = true;
        ff.rate = 0.0f;
        ff.burst = 28;
        ff.area = {90.0f, 90.0f, 8.0f};
        ff.offset = {0.0f, 0.0f, 10.0f};
        ff.velocity = {0.0f, 0.0f, 0.0f};
        ff.velocityJitter = {4.0f, 4.0f, 1.0f};
        ff.gravity = 0.0f;
        ff.collide = false;
        ff.lifetime = 1000.0f;
        ff.color = ff.colorEnd = {200, 255, 130, 255};
        ff.mode = obskur::scene::ParticleMode::Emissive;
        ff.emissiveStrength = 2.0f;
        ff.seed = 8;
        reg.emplace<obskur::scene::ParticleEmitter>(scene.spawn({0.0f, 0.0f, 0.0f}), ff);

        // The tree line behind everything, drifting slower than the world.
        reg.emplace<obskur::scene::Backdrop>(
            reg.create(),
            obskur::scene::Backdrop{.image = engine.addSpriteImage("demo_m8/tree_line", treeLine()),
                                    .parallax = {0.3f, 0.1f}});

        if (autopilot) scene.teleport(hero, ground(scene, kForest, 0.0f));
        if (!shot.empty()) scene.teleport(hero, ground(scene, shotSpot, 0.0f));
        const Transform& start = reg.get<Transform>(hero);
        // The hero's lantern: a faint cool light, so the forest is not black.
        lantern = scene.spawn({start.x, start.y, start.z + kLanternHeight});
        reg.emplace<obskur::scene::Light>(
            lantern, obskur::scene::Light{
                         .color = {190, 210, 255, 255}, .intensity = 0.5f, .radius = 40.0f});

        scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                            obskur::scene::playerControl);
        scene.systems().add(obskur::scene::Phase::Gameplay, "hero animation", heroAnimation);
        scene.follow(hero, {.deadzone = {24.0f, 16.0f}, .lookahead = 12.0f});
        scene.updateZones();
        obskur::log::info("demo_m8: the showcase at {:.1f} h, {} zones, {} showcase pieces{}",
                          env.timeOfDay, scene.zones().size(), pieces,
                          autopilot ? ", autopilot on" : "");
    }

    void step(Engine& engine) {
        if (hero == entt::null || !engine.scene().registry().valid(hero)) return;
        auto& scene = engine.scene();
        auto& reg = scene.registry();
        const Transform& t = reg.get<Transform>(hero);
        Transform& l = reg.get<Transform>(lantern);
        l.x = t.x;
        l.y = t.y;
        l.z = t.z + kLanternHeight;

        const obskur::scene::Environment& env = scene.zonedEnvironment();
        std::string zones;
        for (const obskur::scene::Zone& z : scene.zones()) {
            const float w = obskur::scene::zoneWeight(z, scene.zoneFocus());
            if (w > 0.0f) zones += std::format(" {} {:.0f}%", z.name, w * 100.0f);
        }
        engine.setOverlayNote(std::format("hero ({:.0f}, {:.0f}, {:.0f}), zones:{}", t.x, t.y, t.z,
                                          zones.empty() ? " none" : zones));

        if (!shot.empty() && engine.frameCount() >= kShotFrame && engine.lastTarget().width > 0) {
            obskur::log::info("demo_m8: {} {} ({}x{})",
                              obskur::assets::savePng(engine.lastTarget(), shot) ? "saved"
                                                                                 : "could not save",
                              shot, engine.lastTarget().width, engine.lastTarget().height);
            shot.clear();
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        }
        if (!autopilot || done) return;

        if (startBlend < 0.0f) {
            startBlend = env.gradeBlend;
            startLeaves = env.leaves;
            lastBlend = env.gradeBlend;
            lastAmbient = env.ambient;
        }
        float forestBed = 0.0f, courtBed = 0.0f;
        for (const obskur::scene::MixEntry& m : scene.zonedMix("ambience")) {
            if (m.value == kForestBed) forestBed = m.weight;
            if (m.value == kCourtyardBed) courtBed = m.weight;
        }
        if (startForestBed < 0.0f) {
            startForestBed = forestBed;
            lastCourtBed = courtBed;
            lastReverb = env.reverb;
        }
        biggestBedStep = std::max(biggestBedStep, std::abs(courtBed - lastCourtBed));
        biggestReverbStep = std::max(biggestReverbStep, std::abs(env.reverb - lastReverb));
        lastCourtBed = courtBed;
        lastReverb = env.reverb;
        biggestBlendStep = std::max(biggestBlendStep, std::abs(env.gradeBlend - lastBlend));
        biggestAmbientStep = std::max(biggestAmbientStep, std::abs(env.ambient - lastAmbient));
        lastBlend = env.gradeBlend;
        lastAmbient = env.ambient;
        if (waypoint == 0) {
            for (const auto& pool : scene.weather().pools) forestParticles += pool.size();
        }

        glm::vec2 stick{0.0f, 0.0f};
        if (waypoint < std::size(kWaypoints)) {
            const glm::vec2 to = kWaypoints[waypoint] - glm::vec2(t.x, t.y);
            if (glm::length(to) < 6.0f) {
                ++waypoint;
            } else {
                // World direction to screen space: (x − y, (x + y) / 2).
                const glm::vec2 screen{to.x - to.y, (to.x + to.y) * 0.5f};
                stick = glm::normalize(screen) * 0.6f;
            }
        } else {
            accept(engine);
            done = true;
        }
        engine.inputDevices().gamepadAxis(kPadLeftX, stick.x);
        engine.inputDevices().gamepadAxis(kPadLeftY, stick.y);
    }

    void accept(Engine& engine) const {
        // The river's three sources and the torch play (M9.1).
        const std::size_t voices = engine.audio() ? engine.audio()->voiceCount() : 0;
        obskur::log::info("demo_m8: {} audio voices playing", voices);
        // Walking from the forest into the courtyard crossfades the beds and brings the
        // reverb in, both in small steps (M9.2).
        const obskur::audio::Soundscape* sounds = engine.soundscape();
        const bool music = sounds != nullptr && sounds->music() == kMusic;
        obskur::log::info(
            "demo_m8: ambience forest {:.2f} → courtyard {:.2f} (largest step {:.3f}), "
            "reverb → {:.2f} (largest step {:.3f}), music {}",
            startForestBed, lastCourtBed, biggestBedStep, lastReverb, biggestReverbStep,
            music ? "on" : "off");
        const bool soundscape = startForestBed > 0.95f && lastCourtBed > 0.95f &&
                                biggestBedStep < 0.05f && lastReverb > 0.3f &&
                                biggestReverbStep < 0.02f && music;
        obskur::log::info("demo_m8: grade blend {:.2f} → {:.2f} (largest step {:.3f}), ambient "
                          "largest step {:.4f}, leaves {:.2f} with {} forest weather particles",
                          startBlend, lastBlend, biggestBlendStep, biggestAmbientStep, startLeaves,
                          forestParticles);
        const bool blended = startBlend < 0.05f && lastBlend > 0.95f;
        const bool smooth = biggestBlendStep < 0.05f && biggestAmbientStep < 0.02f;
        if (blended && smooth && soundscape && startLeaves > 0.0f && forestParticles > 0 &&
            voices >= 4 && obskur::gfx::debugCounters().errors == 0) {
            obskur::log::info("demo_m8: acceptance ok (walking from the forest into the courtyard "
                              "blends light and grading smoothly)");
        } else {
            obskur::log::error("demo_m8: acceptance failed");
        }
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> args) {
    auto demo = std::make_shared<Demo>();
    std::string assets = OBSKUR_DEMO_ASSETS;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "--autopilot") demo->autopilot = true;
        if (a == "--shot" && i + 1 < args.size()) demo->shot = args[++i];
        if (a == "--assets" && i + 1 < args.size()) assets = args[++i];
        if (a == "--at" && i + 2 < args.size()) {
            const float x = std::strtof(args[i + 1], nullptr);
            const float y = std::strtof(args[i + 2], nullptr);
            demo->shotSpot = glm::vec2(x, y) * 16.0f;
            i += 2;
        }
        if (a == "--hour" && i + 1 < args.size()) {
            // std::from_chars for float is missing from Apple's libc++: go through strtof.
            const char* h = args[++i];
            char* end = nullptr;
            const float v = std::strtof(h, &end);
            if (end != h && *end == '\0' && std::isfinite(v)) demo->hour = v;
        }
    }
    obskur::RenderDesc render{};
    // The screenshot is the reference resolution exactly: no expansion, no smooth margin.
    if (!demo->shot.empty()) render.scaleMode = obskur::ScaleMode::IntegerLetterbox;
    return {
        .title = "ObskurEngine demo M8",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.06f, 0.055f, 0.1f, 1.0f},
        .render = render,
        .assets = {.folders = {assets}},
        .start =
            [demo](Engine& engine) {
                demo->build(engine);
                engine.setFixedUpdateHook([demo, &engine](double) { demo->step(engine); });
                demo->step(engine);
            },
    };
}
