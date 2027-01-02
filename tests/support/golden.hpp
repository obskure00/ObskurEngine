#pragma once

// Golden-image comparison for the render tests (ARCHITECTURE.md §18.2). Pure CPU code, so the
// headless obskur_tests can test the comparison itself on every platform.

#include "sim/assets/image.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace obskur::test {

struct ImageDiff {
    bool sizeMismatch = false;
    int differingPixels = 0; // pixels where some channel differs by more than the tolerance
    int maxDelta = 0;        // largest per-channel difference over the whole image
    glm::ivec2 firstPos{-1, -1}; // first differing pixel in reading order (top-left origin)
    glm::u8vec4 firstActual{0, 0, 0, 0};
    glm::u8vec4 firstExpected{0, 0, 0, 0};
    // Same size as the inputs: matching pixels are the expected image dimmed to grey, differing
    // pixels are solid magenta. Empty on a size mismatch.
    assets::Image visual;

    bool matches() const { return !sizeMismatch && differingPixels == 0; }
};

// Compares two RGBA8 images. A pixel matches when every channel differs by at most tolerance.
ImageDiff compareImages(const assets::Image& actual, const assets::Image& expected, int tolerance);

// One line that says what differs, for a test failure message.
std::string describe(const ImageDiff& diff, const assets::Image& actual,
                     const assets::Image& expected, int tolerance);

struct GoldenConfig {
    std::filesystem::path goldenDir; // committed goldens: <goldenDir>/<name>.png
    std::filesystem::path outDir; // failure output: <name>.actual/.expected/.diff.png
    bool update = false; // write the actual image as the new golden and pass
    std::string_view profile{}; // a registered renderer, or empty for the canonical PNG
};

// Registered once by the render runner. Headless comparisons need no GL context.
using GoldenProfile = std::string_view (*)();
void setGoldenProfileDetector(GoldenProfile detector);

// Tie a renderer-specific PNG to the exact dimensions and pixels of the canonical
// image. Replacing the canonical image invalidates old profiles automatically.
std::filesystem::path profilePath(const GoldenConfig& config, std::string_view name,
                                  const assets::Image& canonical);

// The defaults for this build: the committed golden folder, the build's render_out folder,
// and update mode when the environment variable OBSKUR_UPDATE_GOLDENS is set to 1.
GoldenConfig defaultGoldenConfig();

struct GoldenResult {
    bool passed = false;
    std::string message;
};

// Compares actual against <goldenDir>/<name>.png. On a mismatch, writes the actual, expected
// and diff images into outDir and explains the difference in the message.
GoldenResult checkGolden(std::string_view name, const assets::Image& actual, int tolerance,
                         const GoldenConfig& config);

} // namespace obskur::test
