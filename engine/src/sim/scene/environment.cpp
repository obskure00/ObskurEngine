#include "sim/scene/environment.hpp"

#include <glm/geometric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <functional>
#include <map>
#include <numbers>

namespace obskur::scene {
namespace {

glm::vec3 linear(glm::u8vec3 c) {
    return {srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b)};
}

std::uint8_t encode(float l) {
    l = std::clamp(l, 0.0f, 1.0f);
    const double e = l <= 0.0031308f ? l * 12.92 : 1.055 * std::pow(double(l), 1.0 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(std::lround(std::clamp(e, 0.0, 1.0) * 255.0));
}

glm::u8vec3 mixColor(glm::u8vec3 a, glm::u8vec3 b, float t) {
    const glm::vec3 m = glm::mix(linear(a), linear(b), t);
    return {encode(m.r), encode(m.g), encode(m.b)};
}

float wrapHours(double h) {
    return static_cast<float>(std::fmod(std::fmod(h, 24.0) + 24.0, 24.0));
}

// The horizon fade shared by the sun and the moon.
float horizonFade(float z) {
    return std::clamp(z / 0.1f, 0.0f, 1.0f);
}

using json = nlohmann::json;

std::string hexColor(glm::u8vec3 c) {
    return std::format("#{:02x}{:02x}{:02x}", c.r, c.g, c.b);
}

bool readColor(const json& j, glm::u8vec3& out) {
    if (!j.is_string()) return false;
    const std::string s = j.get<std::string>();
    if (s.size() != 7 || s[0] != '#') return false;
    unsigned v = 0;
    const char* const end = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(s.data() + 1, end, v, 16);
    if (ec != std::errc() || ptr != end) return false;
    out = {static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 8),
           static_cast<std::uint8_t>(v)};
    return true;
}

template <typename T>
bool readNumber(const json& j, T& out) {
    if (!j.is_number()) return false;
    out = j.get<T>();
    return true;
}

// One reader and writer per field, by name.
template <typename S>
struct Field {
    std::function<json(const S&)> write;
    std::function<bool(const json&, S&)> read;
    // out = a mixed t of the way to b (zones, M8.8).
    std::function<void(S&, const S&, const S&, float)> mix;
};

template <typename S>
Field<S> number(float S::*m) {
    return {[m](const S& s) { return json(s.*m); },
            [m](const json& j, S& s) { return readNumber(j, s.*m); },
            [m](S& o, const S& a, const S& b, float t) { o.*m = glm::mix(a.*m, b.*m, t); }};
}
Field<Environment> bounded(float Environment::*m, float low, float high) {
    auto field = number(m);
    field.read = [=](const json& j, Environment& env) {
        double value{};
        if (!readNumber(j, value) || !std::isfinite(value) || value < low || value > high)
            return false;
        env.*m = static_cast<float>(value);
        return true;
    };
    return field;
}

template <typename S>
Field<S> integer(int S::*m) {
    return {[m](const S& s) { return json(s.*m); },
            [m](const json& j, S& s) { return j.is_number_integer() && readNumber(j, s.*m); },
            [m](S& o, const S& a, const S& b, float t) {
                o.*m = static_cast<int>(std::lround(glm::mix(float(a.*m), float(b.*m), t)));
            }};
}
template <typename S>
Field<S> boolean(bool S::*m) {
    return {[m](const S& s) { return json(s.*m); },
            [m](const json& j, S& s) {
                if (!j.is_boolean()) return false;
                s.*m = j.get<bool>();
                return true;
            },
            [m](S& o, const S& a, const S& b, float t) { o.*m = t >= 0.5f ? b.*m : a.*m; }};
}
template <typename S>
Field<S> color(glm::u8vec3 S::*m) {
    return {[m](const S& s) { return json(hexColor(s.*m)); },
            [m](const json& j, S& s) { return readColor(j, s.*m); },
            [m](S& o, const S& a, const S& b, float t) { o.*m = mixColor(a.*m, b.*m, t); }};
}
template <typename S>
Field<S> text(std::string S::*m) {
    return {[m](const S& s) { return json(s.*m); },
            [m](const json& j, S& s) {
                if (!j.is_string()) return false;
                s.*m = j.get<std::string>();
                return true;
            },
            // Names switch as soon as b has any weight, so a zone that brings its own LUT as
            // gradeLutB fades it in with gradeBlend instead of jumping half way.
            [m](S& o, const S& a, const S& b, float t) { o.*m = t > 0.0f ? b.*m : a.*m; }};
}

const std::vector<std::pair<std::string, Field<TimeKey>>>& keyFields() {
    static const std::vector<std::pair<std::string, Field<TimeKey>>> fields{
        {"hour", number(&TimeKey::hour)},
        {"skyColor", color(&TimeKey::skyColor)},
        {"groundColor", color(&TimeKey::groundColor)},
        {"ambient", number(&TimeKey::ambient)},
        {"sunColor", color(&TimeKey::sunColor)},
        {"sunIntensity", number(&TimeKey::sunIntensity)},
        {"moonIntensity", number(&TimeKey::moonIntensity)},
        {"gradeBlend", number(&TimeKey::gradeBlend)},
        {"vignetteStrength", number(&TimeKey::vignetteStrength)},
    };
    return fields;
}

const std::vector<std::pair<std::string, Field<Environment>>>& environmentFields() {
    static const std::vector<std::pair<std::string, Field<Environment>>> fields{
        {"lit", boolean(&Environment::lit)},
        {"timeOfDay", number(&Environment::timeOfDay)},
        {"noonElevation", number(&Environment::noonElevation)},
        {"skyColor", color(&Environment::skyColor)},
        {"groundColor", color(&Environment::groundColor)},
        {"ambient", number(&Environment::ambient)},
        {"sunColor", color(&Environment::sunColor)},
        {"sunIntensity", number(&Environment::sunIntensity)},
        {"sunWrap", number(&Environment::sunWrap)},
        {"lightBands", integer(&Environment::lightBands)},
        {"bandDither", number(&Environment::bandDither)},
        {"terrainShadows", boolean(&Environment::terrainShadows)},
        {"gradeLut", text(&Environment::gradeLut)},
        {"gradeLutB", text(&Environment::gradeLutB)},
        {"gradeBlend", number(&Environment::gradeBlend)},
        {"vignetteStrength", number(&Environment::vignetteStrength)},
        {"vignetteColor", color(&Environment::vignetteColor)},
        {"vignetteInner", number(&Environment::vignetteInner)},
        {"vignetteBands", integer(&Environment::vignetteBands)},
        {"moonColor", color(&Environment::moonColor)},
        {"moonIntensity", number(&Environment::moonIntensity)},
        {"dayMinutes", number(&Environment::dayMinutes)},
        {"windX", number(&Environment::windX)},
        {"windY", number(&Environment::windY)},
        {"windGust", number(&Environment::windGust)},
        {"windGustHz", number(&Environment::windGustHz)},
        {"windGustScale", number(&Environment::windGustScale)},
        {"windSway", number(&Environment::windSway)},
        {"fogDensity", number(&Environment::fogDensity)},
        {"fogHeight", number(&Environment::fogHeight)},
        {"fogMax", number(&Environment::fogMax)},
        {"fogColor", color(&Environment::fogColor)},
        {"fogNoise", number(&Environment::fogNoise)},
        {"fogNoiseScale", number(&Environment::fogNoiseScale)},
        {"fogBands", integer(&Environment::fogBands)},
        {"cloudCover", number(&Environment::cloudCover)},
        {"cloudStrength", number(&Environment::cloudStrength)},
        {"cloudHeight", number(&Environment::cloudHeight)},
        {"cloudScale", number(&Environment::cloudScale)},
        {"cloudSoftness", number(&Environment::cloudSoftness)},
        {"cloudSpeed", number(&Environment::cloudSpeed)},
        {"bloomCap", bounded(&Environment::bloomCap, 0.0f, 64.0f)},
        {"bloomSpread", bounded(&Environment::bloomSpread, 0.0f, 1.0f)},
        {"fogCap", bounded(&Environment::fogCap, 0.0f, 1.0f)},
        {"shaftCap", bounded(&Environment::shaftCap, 0.0f, 64.0f)},
        {"gradeStrength", bounded(&Environment::gradeStrength, 0.0f, 1.0f)},
        {"exposure", bounded(&Environment::exposure, -8.0f, 8.0f)},
        {"bloomIntensity", number(&Environment::bloomIntensity)},
        {"bloomThreshold", number(&Environment::bloomThreshold)},
        {"bloomBands", integer(&Environment::bloomBands)},
        {"rain", number(&Environment::rain)},
        {"snow", number(&Environment::snow)},
        {"leaves", number(&Environment::leaves)},
        {"weatherHeight", number(&Environment::weatherHeight)},
        {"rainColor", color(&Environment::rainColor)},
        {"snowColor", color(&Environment::snowColor)},
        {"leafColor", color(&Environment::leafColor)},
        {"wetness", number(&Environment::wetness)},
        {"wetSpecular", number(&Environment::wetSpecular)},
        {"reflectStrength", number(&Environment::reflectStrength)},
        {"reflectFade", number(&Environment::reflectFade)},
        {"reflectDepth", number(&Environment::reflectDepth)},
        {"waterColor", color(&Environment::waterColor)},
        {"reflectTint", number(&Environment::reflectTint)},
        {"rippleAmplitude", number(&Environment::rippleAmplitude)},
        {"rippleLength", number(&Environment::rippleLength)},
        {"rippleHz", number(&Environment::rippleHz)},
        {"waterGlint", number(&Environment::waterGlint)},
        {"waterSky", number(&Environment::waterSky)},
        {"ambience", text(&Environment::ambience)},
        {"ambienceVolume", number(&Environment::ambienceVolume)},
        {"music", text(&Environment::music)},
        {"musicVolume", number(&Environment::musicVolume)},
        {"musicFade", number(&Environment::musicFade)},
        {"muffle", number(&Environment::muffle)},
        {"reverb", number(&Environment::reverb)},
        {"reverbRoom", number(&Environment::reverbRoom)},
        {"reverbDamping", number(&Environment::reverbDamping)},
    };
    return fields;
}

template <typename S>
bool readObject(const json& j, S& out, const std::vector<std::pair<std::string, Field<S>>>& fields,
                std::string_view where, std::string* error,
                const std::function<bool(const std::string&, const json&)>& extra = {}) {
    if (!j.is_object()) {
        if (error != nullptr) *error = std::format("{}: expected an object", where);
        return false;
    }
    for (const auto& [key, value] : j.items()) {
        if (extra && extra(key, value)) continue;
        const auto it = std::find_if(fields.begin(), fields.end(),
                                     [&](const auto& f) { return f.first == key; });
        if (it == fields.end()) {
            if (error != nullptr && error->empty())
                *error = std::format("{}: unknown key \"{}\"", where, key);
            return false;
        }
        if (!it->second.read(value, out)) {
            if (error != nullptr && error->empty())
                *error = std::format("{}: bad value for \"{}\"", where, key);
            return false;
        }
    }
    return true;
}

} // namespace

float srgbToLinear(std::uint8_t code) {
    const double c = code / 255.0;
    return static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
}

glm::vec3 sunDirection(const Environment& env) {
    constexpr double pi = std::numbers::pi;
    const double hours = std::fmod(std::fmod(double(env.timeOfDay), 24.0) + 24.0, 24.0);
    // Azimuth from north, clockwise: east (90°) at 6, south at 12, west at 18.
    const double azimuth = (90.0 + (hours - 6.0) * 15.0) * pi / 180.0;
    const double elevation =
        double(env.noonElevation) * pi / 180.0 * std::sin((hours - 6.0) / 12.0 * pi);
    const double flat = std::cos(elevation);
    const glm::dvec3 d{std::sin(azimuth) * flat, -std::cos(azimuth) * flat, std::sin(elevation)};
    return glm::normalize(glm::vec3(d));
}

glm::vec3 sunLight(const Environment& env) {
    // Fade over the last few degrees above the horizon instead of switching off.
    return linear(env.sunColor) * env.sunIntensity * horizonFade(sunDirection(env).z);
}

glm::vec3 moonDirection(const Environment& env) {
    return -sunDirection(env);
}

glm::vec3 moonLight(const Environment& env) {
    return linear(env.moonColor) * env.moonIntensity * horizonFade(moonDirection(env).z);
}

glm::vec3 keyLightDirection(const Environment& env) {
    const glm::vec3 sun = sunDirection(env);
    return sun.z >= 0.0f || env.moonIntensity <= 0.0f ? sun : -sun;
}

glm::vec3 keyLight(const Environment& env) {
    return sunDirection(env).z >= 0.0f ? sunLight(env) : moonLight(env);
}

void advanceDay(Environment& env, double dt) {
    if (env.dayMinutes > 0.0f) {
        env.timeOfDay =
            wrapHours(double(env.timeOfDay) + dt * 24.0 / (double(env.dayMinutes) * 60.0));
    }
    applyCycle(env);
}

void applyCycle(Environment& env) {
    if (env.cycle.empty()) return;
    std::vector<TimeKey> keys = env.cycle;
    for (TimeKey& k : keys) k.hour = wrapHours(k.hour);
    std::stable_sort(keys.begin(), keys.end(),
                     [](const TimeKey& a, const TimeKey& b) { return a.hour < b.hour; });
    const float h = wrapHours(env.timeOfDay);
    // The keys around h, wrapping at midnight.
    std::size_t next = 0;
    while (next < keys.size() && keys[next].hour <= h) ++next;
    const TimeKey& b = keys[next % keys.size()];
    const TimeKey& a = keys[(next + keys.size() - 1) % keys.size()];
    float span = b.hour - a.hour;
    if (span <= 0.0f) span += 24.0f;
    float into = h - a.hour;
    if (into < 0.0f) into += 24.0f;
    const float t = keys.size() == 1 ? 0.0f : std::clamp(into / span, 0.0f, 1.0f);
    env.skyColor = mixColor(a.skyColor, b.skyColor, t);
    env.groundColor = mixColor(a.groundColor, b.groundColor, t);
    env.ambient = glm::mix(a.ambient, b.ambient, t);
    env.sunColor = mixColor(a.sunColor, b.sunColor, t);
    env.sunIntensity = glm::mix(a.sunIntensity, b.sunIntensity, t);
    env.moonIntensity = glm::mix(a.moonIntensity, b.moonIntensity, t);
    env.gradeBlend = glm::mix(a.gradeBlend, b.gradeBlend, t);
    env.vignetteStrength = glm::mix(a.vignetteStrength, b.vignetteStrength, t);
}

Environment blendEnvironment(const Environment& a, const Environment& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= 0.0f) return a;
    if (t >= 1.0f) {
        Environment out = b;
        out.cycle = a.cycle;
        return out;
    }
    Environment out = a;
    for (const auto& [key, field] : environmentFields()) field.mix(out, a, b, t);
    return out;
}

std::string environmentToJson(const Environment& env) {
    json j = json::object();
    for (const auto& [key, field] : environmentFields()) j[key] = field.write(env);
    json cycle = json::array();
    for (const TimeKey& k : env.cycle) {
        json o = json::object();
        for (const auto& [key, field] : keyFields()) o[key] = field.write(k);
        cycle.push_back(std::move(o));
    }
    j["cycle"] = std::move(cycle);
    return j.dump(2);
}

std::optional<Environment> environmentFromJson(std::string_view text, std::string* error,
                                               const Environment* base) {
    if (error != nullptr) error->clear();
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        if (error != nullptr) *error = "not valid JSON";
        return std::nullopt;
    }
    Environment env = base != nullptr ? *base : Environment{};
    const auto cycle = [](const std::string& key, const json&) { return key == "cycle"; };
    if (!readObject(j, env, environmentFields(), "environment", error, cycle)) return std::nullopt;
    if (j.contains("cycle")) {
        const json& c = j["cycle"];
        if (!c.is_array()) {
            if (error != nullptr) *error = "environment: \"cycle\" is not an array";
            return std::nullopt;
        }
        env.cycle.clear();
        for (std::size_t i = 0; i < c.size(); ++i) {
            TimeKey key;
            if (!readObject(c[i], key, keyFields(), std::format("cycle[{}]", i), error)) {
                return std::nullopt;
            }
            env.cycle.push_back(key);
        }
    } else if (!env.cycle.empty()) {
        // A preset that sets a keyed value without a cycle of its own means that value: the
        // base's cycle would overwrite it at the next step, so it goes.
        for (const auto& [key, field] : keyFields()) {
            if (key != "hour" && j.contains(key)) {
                env.cycle.clear();
                break;
            }
        }
    }
    return env;
}

glm::vec3 skyLight(const Environment& env) {
    return linear(env.skyColor) * env.ambient;
}

glm::vec3 groundLight(const Environment& env) {
    return linear(env.groundColor) * env.ambient;
}

glm::vec3 fogLight(const Environment& env) {
    const auto luma = [](glm::vec3 c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; };
    const float brightness = std::clamp(luma(skyLight(env)) + luma(keyLight(env)), 0.0f, 1.0f);
    return linear(env.fogColor) * brightness;
}

glm::vec2 windOffset(const Environment& env, double seconds, float speed, float period) {
    const auto axis = [&](float wind) {
        const double d = double(wind) * double(speed) * seconds;
        if (period <= 0.0f) return static_cast<float>(d);
        const double p = double(period);
        return static_cast<float>(std::fmod(std::fmod(d, p) + p, p));
    };
    return {axis(env.windX), axis(env.windY)};
}

} // namespace obskur::scene
