#pragma once

// Player settings (ARCHITECTURE.md §7.6, §16, roadmap M9.7): audio bus volumes, the window and
// scale mode, vsync. The Engine keeps them, with the input bindings, as JSON files in the
// preference path (settings.json and bindings.json), so they survive a restart.

#include <obskur/app.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace obskur {

struct Settings {
    float masterVolume = 1.0f;
    float musicVolume = 0.8f;
    float sfxVolume = 1.0f;
    float ambienceVolume = 1.0f;
    float uiVolume = 0.8f;
    ScaleMode scaleMode = ScaleMode::IntegerExpand;
    int uiScale = 0; // 0 follows the project's viewport, otherwise integer device pixels
    int uiSafeInset = 0; // additional clear space on each side in interface pixels
    bool fullscreen = false;
    bool vsync = true;
    bool highContrast = false;
    bool numberedSlots = false;
    bool subtitles = false; // dock NPC barks at the bottom of the safe area
    bool reducedMotion = false;
    bool impactSounds = true;
    bool vibration = false;
    float flashIntensity = 1.0f;
    std::string locale; // empty: the string tables' fallback locale (M11.4)

    friend bool operator==(const Settings&, const Settings&) = default;
};

std::string settingsToJson(const Settings& s);
// Fields that are missing keep their defaults; volumes are clamped to [0, 1]. nullopt (with a
// reason) for text that is not a JSON object or has a field of the wrong type.
std::optional<Settings> settingsFromJson(std::string_view json, std::string* error = nullptr);

} // namespace obskur
