#include "support/golden.hpp"
#include "core/hash.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <string>

namespace obskur::test {
namespace {

constexpr glm::u8vec4 kDiffColor{255, 0, 255, 255};
GoldenProfile detectProfile = nullptr;

std::string rgba(glm::u8vec4 c) {
    return std::format("({} {} {} {})", c.r, c.g, c.b, c.a);
}

glm::u8vec4 dimmed(glm::u8vec4 c) {
    // Rec. 601 luma, darkened, so the magenta differences stand out.
    const int luma = (299 * c.r + 587 * c.g + 114 * c.b) / 1000;
    const auto v = static_cast<std::uint8_t>(32 + luma / 3);
    return {v, v, v, 255};
}

} // namespace

ImageDiff compareImages(const assets::Image& actual, const assets::Image& expected, int tolerance) {
    ImageDiff diff;
    if (actual.width != expected.width || actual.height != expected.height) {
        diff.sizeMismatch = true;
        return diff;
    }

    diff.visual = assets::Image(expected.width, expected.height);
    for (int y = 0; y < expected.height; ++y) {
        for (int x = 0; x < expected.width; ++x) {
            const glm::u8vec4 a = actual.at(x, y);
            const glm::u8vec4 e = expected.at(x, y);
            int delta = 0;
            for (int c = 0; c < 4; ++c) delta = std::max(delta, std::abs(int(a[c]) - int(e[c])));
            diff.maxDelta = std::max(diff.maxDelta, delta);

            if (delta > tolerance) {
                if (diff.differingPixels == 0) {
                    diff.firstPos = {x, y};
                    diff.firstActual = a;
                    diff.firstExpected = e;
                }
                ++diff.differingPixels;
                diff.visual.set(x, y, kDiffColor);
            } else {
                diff.visual.set(x, y, dimmed(e));
            }
        }
    }
    return diff;
}

std::string describe(const ImageDiff& diff, const assets::Image& actual,
                     const assets::Image& expected, int tolerance) {
    if (diff.sizeMismatch) {
        return std::format("size differs: got {}x{}, want {}x{}", actual.width, actual.height,
                           expected.width, expected.height);
    }
    if (diff.differingPixels == 0) {
        return std::format("matches (max channel delta {}, tolerance {})", diff.maxDelta,
                           tolerance);
    }
    return std::format("{} of {} pixels differ by more than {} per channel (max delta {}); "
                       "first at x={} y={} (top-left origin): got {}, want {}",
                       diff.differingPixels, expected.width * expected.height, tolerance,
                       diff.maxDelta, diff.firstPos.x, diff.firstPos.y, rgba(diff.firstActual),
                       rgba(diff.firstExpected));
}

void setGoldenProfileDetector(GoldenProfile detector) {
    detectProfile = detector;
}

std::filesystem::path profilePath(const GoldenConfig& config, std::string_view name,
                                  const assets::Image& canonical) {
    Fnv1a64 hash;
    hash.u32(static_cast<std::uint32_t>(canonical.width));
    hash.u32(static_cast<std::uint32_t>(canonical.height));
    hash.bytes(canonical.pixels);
    return config.goldenDir / "profiles" / config.profile /
           std::format("{}-{:016x}.png", name, hash.value());
}

GoldenConfig defaultGoldenConfig() {
    GoldenConfig config;
    config.goldenDir = OBSKUR_GOLDEN_DIR;
    config.outDir = OBSKUR_RENDER_OUT_DIR;
    if (detectProfile) config.profile = detectProfile();
    if (!config.profile.empty()) config.outDir /= config.profile;
    const char* update = std::getenv("OBSKUR_UPDATE_GOLDENS"); // NOLINT(concurrency-mt-unsafe)
    config.update = update != nullptr && std::string_view(update) == "1";
    return config;
}

GoldenResult checkGolden(std::string_view name, const assets::Image& actual, int tolerance,
                         const GoldenConfig& config) {
    const std::filesystem::path goldenPath = config.goldenDir / (std::string(name) + ".png");

    if (config.update) {
        if (!config.profile.empty()) {
            return {false, "Use the reference renderer to update canonical goldens"};
        }
        if (!assets::savePng(actual, goldenPath)) {
            return {false, std::format("could not write golden {}", goldenPath.string())};
        }
        return {true, std::format("updated golden {}", goldenPath.string())};
    }

    const std::filesystem::path actualPath = config.outDir / (std::string(name) + ".actual.png");
    auto expected = assets::loadPng(goldenPath);
    if (!expected) {
        assets::savePng(actual, actualPath);
        return {false, std::format("golden '{}' is missing or unreadable at {}; wrote the actual "
                                   "image to {}. Run with OBSKUR_UPDATE_GOLDENS=1 to create it.",
                                   name, goldenPath.string(), actualPath.string())};
    }

    // Choose one expectation before comparing, never on the basis of the result.
    // If there is no dedicated fixture the original PNG remains authoritative.
    if (!config.profile.empty()) {
        const auto path = profilePath(config, name, *expected);
        if (std::filesystem::exists(path)) {
            auto image = assets::loadPng(path);
            if (!image || image->width != expected->width || image->height != expected->height)
                return {false, std::format("invalid renderer golden {}", path.string())};
            expected = std::move(image);
        }
    }
    const ImageDiff diff = compareImages(actual, *expected, tolerance);
    if (diff.matches()) return {true, {}};

    const std::filesystem::path expectedPath =
        config.outDir / (std::string(name) + ".expected.png");
    const std::filesystem::path diffPath = config.outDir / (std::string(name) + ".diff.png");
    assets::savePng(actual, actualPath);
    assets::savePng(*expected, expectedPath);
    std::string files = std::format("{} and {}", actualPath.string(), expectedPath.string());
    if (!diff.visual.empty() && assets::savePng(diff.visual, diffPath)) {
        files = std::format("{}, {} and {} (differences in magenta)", actualPath.string(),
                            expectedPath.string(), diffPath.string());
    }
    if (!config.profile.empty()) {
        return {false, std::format("golden '{}': {}. Wrote {}. Compare profile {} with the "
                                   "reference renderer before reviewing a replacement.",
                                   name, describe(diff, actual, *expected, tolerance), files,
                                   config.profile)};
    }
    return {false, std::format("golden '{}': {}. Wrote {}. If the change is intended, rerun with "
                               "OBSKUR_UPDATE_GOLDENS=1 and commit the new golden.",
                               name, describe(diff, actual, *expected, tolerance), files)};
}

} // namespace obskur::test
