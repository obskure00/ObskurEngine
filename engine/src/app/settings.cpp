#include "app/settings.hpp"

#include "render/output_scale.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace obskur {

namespace {

// A volume to three decimals, so the file reads 0.8 rather than 0.800000011920929.
double tidy(float v) {
    return std::round(static_cast<double>(v) * 1000.0) / 1000.0;
}

} // namespace

std::string settingsToJson(const Settings& s) {
    const nlohmann::json j = {
        {"audio",
         {{"master", tidy(s.masterVolume)},
          {"music", tidy(s.musicVolume)},
          {"sfx", tidy(s.sfxVolume)},
          {"ambience", tidy(s.ambienceVolume)},
          {"ui", tidy(s.uiVolume)}}},
        {"video",
         {{"scaleMode", std::string(render::scaleModeName(s.scaleMode))},
          {"uiScale", s.uiScale},
          {"uiSafeInset", s.uiSafeInset},
          {"fullscreen", s.fullscreen},
          {"vsync", s.vsync}}},
        {"combat",
         {{"reducedMotion", s.reducedMotion},
          {"impactSounds", s.impactSounds},
          {"vibration", s.vibration},
          {"flashIntensity", tidy(s.flashIntensity)}}},
        {"accessibility",
         {{"highContrast", s.highContrast},
          {"numberedSlots", s.numberedSlots},
          {"subtitles", s.subtitles}}},
        {"text", {{"locale", s.locale}}},
    };
    return j.dump(2) + "\n";
}

std::optional<Settings> settingsFromJson(std::string_view text, std::string* error) {
    const auto fail = [error](std::string message) -> std::optional<Settings> {
        if (error) *error = "settings: " + message;
        return std::nullopt;
    };
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return fail("not a JSON object");
    Settings s;
    const auto fraction = [&](const nlohmann::json& group, const char* key, float& out) {
        if (!group.contains(key)) return true;
        if (!group[key].is_number()) return false;
        out = std::clamp(group[key].get<float>(), 0.0f, 1.0f);
        return true;
    };
    if (j.contains("audio")) {
        const auto& a = j["audio"];
        if (!a.is_object()) return fail("audio is not an object");
        if (!fraction(a, "master", s.masterVolume) || !fraction(a, "music", s.musicVolume) ||
            !fraction(a, "sfx", s.sfxVolume) || !fraction(a, "ambience", s.ambienceVolume) ||
            !fraction(a, "ui", s.uiVolume)) {
            return fail("volumes are numbers");
        }
    }
    if (j.contains("video")) {
        const auto& v = j["video"];
        if (!v.is_object()) return fail("video is not an object");
        const auto readSize = [&](const char* name, int maximum, int& value) {
            if (!v.contains(name)) return true;
            const auto& field = v[name];
            if (!field.is_number_integer() || field < 0 || field > maximum) return false;
            value = field.get<int>();
            return true;
        };
        if (!readSize("uiScale", render::kMaxUiScale, s.uiScale))
            return fail("uiScale must be an integer from 0 to 8");
        if (!readSize("uiSafeInset", render::kMaxUiInset, s.uiSafeInset))
            return fail("uiSafeInset must be an integer from 0 to 32");
        if (v.contains("scaleMode")) {
            const auto mode = v["scaleMode"].is_string()
                                  ? render::parseScaleMode(v["scaleMode"].get<std::string>())
                                  : std::nullopt;
            if (!mode) return fail("unknown scaleMode");
            s.scaleMode = *mode;
        }
        for (const auto& [key, field] :
             {std::pair{"fullscreen", &s.fullscreen}, std::pair{"vsync", &s.vsync}}) {
            if (!v.contains(key)) continue;
            if (!v[key].is_boolean()) return fail(std::string(key) + " is true or false");
            *field = v[key].get<bool>();
        }
    }
    if (j.contains("combat")) {
        const auto& c = j["combat"];
        if (!c.is_object()) return fail("combat is not an object");
        if (!fraction(c, "flashIntensity", s.flashIntensity))
            return fail("flashIntensity must be a number");
        for (const auto& [key, field] :
             {std::pair{"reducedMotion", &s.reducedMotion},
              std::pair{"impactSounds", &s.impactSounds}, std::pair{"vibration", &s.vibration}}) {
            if (!c.contains(key)) continue;
            if (!c[key].is_boolean()) return fail(std::string(key) + " is true or false");
            *field = c[key].get<bool>();
        }
    }
    if (j.contains("accessibility")) {
        const auto& a = j["accessibility"];
        if (!a.is_object()) return fail("accessibility is not an object");
        for (const auto& [key, field] :
             {std::pair{"highContrast", &s.highContrast},
              std::pair{"numberedSlots", &s.numberedSlots}, std::pair{"subtitles", &s.subtitles}}) {
            if (!a.contains(key)) continue;
            if (!a[key].is_boolean()) return fail(std::string(key) + " is true or false");
            *field = a[key].get<bool>();
        }
    }
    if (j.contains("text")) {
        const auto& t = j["text"];
        if (!t.is_object()) return fail("text is not an object");
        if (t.contains("locale")) {
            if (!t["locale"].is_string()) return fail("locale is text");
            s.locale = t["locale"].get<std::string>();
        }
    }
    return s;
}

} // namespace obskur
