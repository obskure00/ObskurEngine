#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

namespace obskur::render {

// These switches affect only the world lighting passes. All presets keep
// the same sprite sampling, camera, UI, simulation and art target.
enum class Shadows { Full, Local, Blobs };
struct Quality {
    Shadows shadows = Shadows::Full;
    bool bloom = true;
    bool fog = true;
    bool softShadows = false; // smooth contact discs and a wider sun source
    friend bool operator==(const Quality&, const Quality&) = default;
};

inline std::optional<Quality> parseQuality(std::string_view name) {
    if (name == "full") return Quality{};
    if (name == "soft") return Quality{.softShadows = true};
    if (name == "balanced") return Quality{.shadows = Shadows::Local};
    if (name == "low") return Quality{.shadows = Shadows::Blobs, .bloom = false, .fog = false};
    return std::nullopt;
}

struct TimingSummary {
    double medianMs;
    double p95Ms;
};

// Interpolate the middle pair for even counts. P95 uses nearest rank.
inline std::optional<TimingSummary> summarizeTimings(std::vector<double> samples) {
    if (samples.empty() || std::any_of(samples.begin(), samples.end(),
                                       [](double t) { return !std::isfinite(t) || t < 0; }))
        return std::nullopt;
    std::sort(samples.begin(), samples.end());
    const auto n = samples.size();
    return TimingSummary{(samples[(n - 1) / 2] + samples[n / 2]) * .5, samples[n - 1 - n / 20]};
}
} // namespace obskur::render
