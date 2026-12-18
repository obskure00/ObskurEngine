#pragma once

// The scene's environment (ARCHITECTURE.md §7.3, §9.7, roadmap M5.3): the light the lighting
// pass uses. Hemisphere ambient mixes a ground and a sky colour by how far a normal points up;
// the sun (or moon) shines from a direction set by the time of day, with a wrapped Lambert term
// so the light reaches a little past the terminator. Colours are authored in sRGB like the art;
// intensities scale their linear values. Weather and zones join in later milestones.
//
// An environment that is not `lit` lights everything with neutral white: the frame is the art
// as drawn (the neutral-light identity, §9.11). Scenes start unlit until they set one.

#include <glm/ext/vector_uint3_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {

// A key of the day cycle (§9.7, roadmap M7.3): the light and grading at an hour. Between keys
// the values are interpolated (colours in linear light), wrapping at midnight.
struct TimeKey {
    float hour = 12.0f;
    glm::u8vec3 skyColor{150, 160, 200};
    glm::u8vec3 groundColor{90, 80, 70};
    float ambient = 0.5f;
    glm::u8vec3 sunColor{255, 236, 205};
    float sunIntensity = 1.0f;
    float moonIntensity = 0.0f;
    float gradeBlend = 0.0f;
    float vignetteStrength = 0.0f;

    bool operator==(const TimeKey&) const = default;
};

struct Environment {
    bool lit = false;
    // Hours, 0–24. The sun rises in the east at 6, stands in the south at 12 and sets in the
    // west at 18 (x is east, y south, z up).
    float timeOfDay = 12.0f;
    // The sun's elevation at noon, in degrees.
    float noonElevation = 60.0f;

    glm::u8vec3 skyColor{150, 160, 200};
    glm::u8vec3 groundColor{90, 80, 70};
    float ambient = 0.5f;

    glm::u8vec3 sunColor{255, 236, 205};
    float sunIntensity = 1.0f;
    // 0: Lambert, N·L clamped; w > 0 lets the light reach (N·L + w) / (1 + w) ≥ 0.
    float sunWrap = 0.3f;

    // Painterly light banding (§9.7): the light's intensity is quantised to this many bands
    // per unit of light (0: off), after a world-anchored ordered dither of `bandDither` bands.
    int lightBands = 0;
    float bandDither = 1.0f;

    // Sun shadows from the shadow heightfield (§9.8, roadmap M6.4): terrain, cliffs and
    // occluders block the sun, with dithered penumbrae.
    bool terrainShadows = true;

    // Colour grading (§9.11, roadmap M7.2): two LUT strips (asset paths of 1024 × 32 PNGs, see
    // render/grading.hpp; empty: identity) mixed by gradeBlend (0: A alone, 1: B alone).
    std::string gradeLut;
    std::string gradeLutB;
    float gradeBlend = 0.0f;

    // Vignette (§9.11): toward the frame's corners the colour mixes into vignetteColor, up to
    // vignetteStrength (0: off) at the corners, starting at vignetteInner of the way from the
    // centre. The amount is quantised to vignetteBands steps with a world-anchored Bayer dither,
    // so it reads as pixel art.
    float vignetteStrength = 0.0f;
    glm::u8vec3 vignetteColor{0, 0, 0};
    float vignetteInner = 0.45f;
    int vignetteBands = 4;

    // The moon (§9.7, roadmap M7.3): it stands opposite the sun and lights the scene while the
    // sun is down, with the same wrap (0: no moon).
    glm::u8vec3 moonColor{150, 170, 230};
    float moonIntensity = 0.0f;

    // The day cycle (roadmap M7.3): timeOfDay advances 24 hours every dayMinutes real minutes
    // of simulation (0: the clock stands still). With keys, each step sets the sky, ground,
    // ambient, sun, moon, grade blend and vignette strength from them at the current hour.
    float dayMinutes = 0.0f;
    std::vector<TimeKey> cycle;

    // Wind (§9.10, roadmap M7.4), world units per second (x east, y south): it drifts the fog
    // and scrolls the clouds.
    float windX = 6.0f;
    float windY = 3.0f;
    // Gusts (§11, roadmap M8.2): the wind's strength swells by up to ±windGust of itself at
    // windGustHz, in waves windGustScale world units long that roll along the wind, so
    // neighbouring trees sway a little out of step. windSway scales how far the wind bends
    // swaying sprites: each leans by Sprite::sway pixels at its top for every windSway world
    // units per second of wind across the screen.
    float windGust = 0.5f;
    float windGustHz = 0.3f;
    float windGustScale = 96.0f;
    float windSway = 6.0f;

    // Height fog (§9.10, roadmap M7.4): below fogHeight (world z) the fog covers
    // fogMax · (1 − e^(−fogDensity · depth below)) of a surface (fogDensity 0: off). fogNoise
    // thins it in drifting patches of fogNoiseScale world units (0: even). It takes fogColor lit
    // by the sky and the key light, and is quantised to fogBands steps with a world-anchored
    // Bayer dither (0: smooth).
    float fogDensity = 0.0f;
    float fogHeight = 12.0f;
    float fogMax = 0.8f;
    glm::u8vec3 fogColor{190, 200, 215};
    float fogNoise = 0.5f;
    float fogNoiseScale = 48.0f;
    int fogBands = 4;

    // Cloud shadows (§9.10, roadmap M7.4): a noise layer at cloudHeight covering cloudCover of
    // the sky (0: off), in cells of cloudScale world units, removes cloudStrength of the key
    // light where the ray toward it crosses a cloud. Edges are dithered over cloudSoftness.
    float cloudCover = 0.0f;
    float cloudStrength = 0.6f;
    float cloudHeight = 256.0f;
    float cloudScale = 160.0f;
    float cloudSoftness = 0.08f;
    // How much faster than the wind the clouds move (they are higher up).
    float cloudSpeed = 2.0f;

    // Pixel bloom (§9.5, §9.11, roadmap M7.6): emissive texels brighter than bloomThreshold
    // (linear, after their sprite's emissive strength) glow into a halo added × bloomIntensity
    // (0: off), quantised to bloomBands steps with a world-anchored Bayer dither (0: smooth).
    float bloomIntensity = 0.0f;
    float bloomThreshold = 0.05f;
    int bloomBands = 4;

    // Atmosphere limits after banding. Additive limits are linear peak RGB per
    // shaft or combined halo. Exposure is in stops before sRGB conversion.
    float bloomCap = 64.0f;
    float bloomSpread = 1.0f;
    float shaftCap = 64.0f;
    float fogCap = 1.0f;
    float gradeStrength = 1.0f;
    float exposure = 0.0f;

    // Weather (§9.10, roadmap M8.4, sim/fx/weather.hpp): how hard it rains, snows and drops
    // leaves, 0–1 each (0: none), in particles that fill the view from weatherHeight world units
    // above the ground, in rainColor, snowColor and leafColor.
    float rain = 0.0f;
    float snow = 0.0f;
    float leaves = 0.0f;
    float weatherHeight = 96.0f;
    glm::u8vec3 rainColor{170, 190, 230};
    glm::u8vec3 snowColor{245, 248, 255};
    glm::u8vec3 leafColor{204, 112, 44};
    // Wet ground (§9.10): surfaces facing up darken by up to 40 % of their albedo with wetness
    // (0–1, 0: dry), and the sun and point lights glint off them with wetSpecular of specular
    // strength at full wetness (in three bands, like the point lights' specular).
    float wetness = 0.0f;
    float wetSpecular = 0.6f;

    // Water (§11, roadmap M8.5): reflective sprites mirror into water pixels (tiles with the
    // water property) whose surface lies up to reflectDepth world units below their foot. The
    // reflection is reflectStrength opaque at the foot, fading by reflectFade of that toward
    // its far end, mixed reflectTint of the way into waterColor. Its rows ripple sideways by up
    // to rippleAmplitude whole pixels in waves rippleLength rows long, rippleHz times a second.
    float reflectStrength = 0.6f;
    float reflectFade = 0.6f;
    float reflectDepth = 32.0f;
    glm::u8vec3 waterColor{40, 90, 120};
    float reflectTint = 0.3f;
    float rippleAmplitude = 1.0f;
    float rippleLength = 7.0f;
    float rippleHz = 0.5f;
    // Water catches the light (§11): its surface normal ripples by up to waterGlint (0: a flat
    // mirror) in world-anchored, drifting noise, so the sun and point lights glint off it in
    // scattered sparkles, and it reflects waterSky of the sky light on top of its albedo.
    float waterGlint = 0.5f;
    float waterSky = 0.15f;

    // Sound (§11, roadmap M9.2). `ambience` is a looping bed and `music` a streamed track (asset
    // paths; empty: none). Zones crossfade beds by their weight rather than switching them
    // (zonedMix); music changes to the strongest zone's track, fading over musicFade seconds.
    // `muffle` (0–1) low-passes the sfx and ambience buses (indoors, underwater); `reverb` is the
    // wet mix of a Freeverb-style reverb on them, reverbRoom its size and reverbDamping how much
    // it dulls the highs (all 0–1).
    std::string ambience;
    float ambienceVolume = 1.0f;
    std::string music;
    float musicVolume = 1.0f;
    float musicFade = 2.0f;
    float muffle = 0.0f;
    float reverb = 0.0f;
    float reverbRoom = 0.5f;
    float reverbDamping = 0.5f;

    bool operator==(const Environment&) const = default;
};

// The direction toward the sun for a time of day (unit length; z < 0 below the horizon).
glm::vec3 sunDirection(const Environment& env);
// The moon's direction: opposite the sun, so it is up while the sun is down.
glm::vec3 moonDirection(const Environment& env);
// The moon's linear colour times its intensity, faded near the horizon like the sun.
glm::vec3 moonLight(const Environment& env);
// The key light the lighting and shadows use: the sun while it is up, otherwise the moon when
// there is one (the sun's direction when there is none).
glm::vec3 keyLightDirection(const Environment& env);
glm::vec3 keyLight(const Environment& env);

// Advances timeOfDay by dt seconds of the day cycle (wrapping to 0–24), then applies the cycle's
// keys at the new hour.
void advanceDay(Environment& env, double dt);
// Sets the keyed values from the cycle at timeOfDay (nothing without keys).
void applyCycle(Environment& env);

// Environment presets (roadmap M7.3) as JSON: every field by name, colours as "#rrggbb", the
// cycle as an array of keys. Reading starts from the defaults (or from *base), so a preset
// names only what it changes; unknown keys are refused with their name in *error. A preset that
// sets a value the cycle keys (sky, ground, ambient, sun, moon intensity, grade blend, vignette
// strength) but has no "cycle" drops the base's cycle, which would otherwise overwrite it.
std::string environmentToJson(const Environment& env);
std::optional<Environment> environmentFromJson(std::string_view json, std::string* error = nullptr,
                                               const Environment* base = nullptr);

// a mixed t (0–1) of the way to b, field by field (zones, §10.5, roadmap M8.8): numbers and
// integers interpolate (integers round), colours mix in linear light, booleans switch at half
// way and names (the LUTs) as soon as t > 0. The cycle stays a's.
Environment blendEnvironment(const Environment& a, const Environment& b, float t);

// The sun's linear colour times its intensity, faded out as it sets (0 below the horizon).
glm::vec3 sunLight(const Environment& env);

// The ambient sky and ground colours, linear, times the ambient intensity.
glm::vec3 skyLight(const Environment& env);
glm::vec3 groundLight(const Environment& env);

// The fog's colour as lit (§9.10, roadmap M7.4): fogColor, linear, times the brightness of the
// sky and the key light together (their luma, at most 1), so fog dims at night.
glm::vec3 fogLight(const Environment& env);

// How far the wind has carried something moving at `speed` times the wind after `seconds`,
// in world units, wrapped to a multiple of `period` in each axis (the noise's period), so the
// offset stays small and exact however long the game runs.
glm::vec2 windOffset(const Environment& env, double seconds, float speed, float period);

// The exact sRGB decode of an 8-bit code (§9.11).
float srgbToLinear(std::uint8_t code);

} // namespace obskur::scene
