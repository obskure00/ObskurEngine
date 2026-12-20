#include "sim/input/recording.hpp"

#include <nlohmann/json.hpp>

#include <cmath>

#include <fstream>
#include <sstream>

namespace obskur::input {
namespace {

constexpr std::string_view kFormat = "obskur-input";
constexpr int kVersion = 1;

void fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

} // namespace

InputRecording::InputRecording(const Bindings& bindings) {
    for (const ActionBinding& a : bindings.actions) actions_.push_back(a.name);
    for (const AxisBinding& a : bindings.axes) axes_.push_back(a.name);
}

std::string InputRecording::toJson() const {
    using nlohmann::json;
    json frames = json::array();
    for (std::size_t i = 0; i < frames_.size();) {
        std::size_t n = 1;
        while (i + n < frames_.size() && frames_[i + n] == frames_[i]) ++n;
        const InputFrame& f = frames_[i];
        json axes = json::array();
        for (const glm::vec2 v : f.axes) axes.push_back({v.x, v.y});
        json entry = {{"a", f.actions}, {"x", axes}, {"m", {f.mouse.x, f.mouse.y}}};
        if (f.cursorGround) entry["ground"] = {f.cursorGround->x, f.cursorGround->y};
        if (n > 1) entry["n"] = n;
        frames.push_back(std::move(entry));
        i += n;
    }
    const json doc = {{"format", kFormat}, {"version", kVersion},     {"actions", actions_},
                      {"axes", axes_},     {"steps", frames_.size()}, {"frames", frames}};
    return doc.dump();
}

std::optional<InputRecording> InputRecording::fromJson(std::string_view text, std::string* error) {
    using nlohmann::json;
    const json doc = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded() || !doc.is_object()) {
        fail(error, "not a JSON object");
        return std::nullopt;
    }
    if (doc.value("format", std::string{}) != kFormat || doc.value("version", 0) != kVersion) {
        fail(error, "not an obskur-input recording, version 1");
        return std::nullopt;
    }
    try {
        InputRecording r;
        r.actions_ = doc.at("actions").get<std::vector<std::string>>();
        r.axes_ = doc.at("axes").get<std::vector<std::string>>();
        for (const json& entry : doc.at("frames")) {
            InputFrame f;
            f.actions = entry.at("a").get<std::vector<std::uint8_t>>();
            for (const json& v : entry.at("x"))
                f.axes.push_back({v.at(0).get<float>(), v.at(1).get<float>()});
            f.mouse = {entry.at("m").at(0).get<float>(), entry.at("m").at(1).get<float>()};
            if (const auto it = entry.find("ground"); it != entry.end()) {
                const glm::vec2 point{it->at(0).get<float>(), it->at(1).get<float>()};
                if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
                    fail(error, "invalid cursor point");
                    return std::nullopt;
                }
                f.cursorGround = point;
            }
            if (f.actions.size() != r.actions_.size() || f.axes.size() != r.axes_.size()) {
                fail(error, "a frame does not match the recording's actions and axes");
                return std::nullopt;
            }
            const std::size_t n = entry.value("n", std::size_t{1});
            for (std::size_t k = 0; k < n; ++k) r.frames_.push_back(f);
        }
        if (doc.value("steps", r.frames_.size()) != r.frames_.size()) {
            fail(error, "the frames do not add up to the recorded steps");
            return std::nullopt;
        }
        return r;
    } catch (const json::exception& e) {
        fail(error, e.what());
        return std::nullopt;
    }
}

bool InputRecording::save(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << toJson() << '\n';
    return static_cast<bool>(out);
}

std::optional<InputRecording> InputRecording::load(const std::filesystem::path& path,
                                                   std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        fail(error, "cannot open " + path.string());
        return std::nullopt;
    }
    std::ostringstream text;
    text << in.rdbuf();
    return fromJson(text.str(), error);
}

} // namespace obskur::input
