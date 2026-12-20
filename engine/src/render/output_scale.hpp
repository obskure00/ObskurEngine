#pragma once

// The output scale calculation (ARCHITECTURE.md §9.12, roadmap M1.2): how big the low-resolution
// target is this frame and where it lands in the window. A pure function of the base resolution,
// the window's size in device pixels (SDL_GetWindowSizeInPixels, so high-DPI displays get true
// device pixels) and the scale mode. No GL, so the headless unit tests cover it.

#include <obskur/app.hpp>

#include "render/camera.hpp"
#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <optional>
#include <string_view>

namespace obskur::render {

// The target is never grown past this on either axis (integer-expand in an extreme aspect
// ratio). GL 3.3 guarantees 1024; every desktop driver the engine targets offers 4096 or more.
inline constexpr int kMaxTargetSize = 4096;

// A rectangle in window pixels: pos is the top-left corner, y points down (SDL's convention).
// It may extend past the window, which then crops it.
struct WindowRect {
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};

    bool operator==(const WindowRect&) const = default;
};

struct OutputLayout {
    glm::ivec2 targetSize{0, 0}; // the low-resolution target to render this frame (W×H)
    // Window pixels per target pixel, rounded down and at least 1. Exact in the integer modes;
    // in fit use scale for the actual fractional mapping (§9.12).
    int integerScale = 1;
    // Exact window pixels per target pixel on each axis: dest.size / targetSize.
    glm::vec2 scale{1.0f, 1.0f};
    // Where the target is drawn. Window pixels outside it are letterbox bars.
    WindowRect dest{};
    // Only the world pass uses a density other than one.
    int artPixelsPerUnit = 1;

    // True when the scale is an integer on both axes, so the upscale is an exact pixel copy.
    bool exact() const { return scale.x == float(integerScale) && scale.y == float(integerScale); }
    bool operator==(const OutputLayout&) const = default;
};

// Computes the layout. Sizes below 1 are treated as 1 for the base; a window with a zero or
// negative size (minimised) gives an empty dest and the base target.
//
// - integer-letterbox: s = the largest integer with base·s inside the window (at least 1); the
//   target is the base; dest is base·s, centred.
// - integer-expand: the same s; the target grows to ceil(window / s) on each axis (never below
//   the base, never above kMaxTargetSize), so dest covers the whole window. When window / s is
//   not whole, dest overhangs by less than s pixels, split as evenly as possible.
// - fit: scale = min(window / base) as a real number; the target is the base; dest is
//   round(base·scale) clamped to the window, centred.
//
// When the window is smaller than the base, s is 1 and dest is centred and cropped (the integer
// modes), or the target is scaled down (fit).
OutputLayout computeOutputLayout(glm::ivec2 base, glm::ivec2 window, ScaleMode mode);

// An independent integer UI grid over the visible game. The safe rectangle
// excludes partially visible cells and optional edge padding, in UI coordinates.
inline constexpr int kMaxUiScale = 8;
inline constexpr int kMaxUiInset = 32;
struct UiViewport {
    OutputLayout layout;
    WindowRect safe;
};
UiViewport uiViewport(const OutputLayout& viewport, glm::ivec2 window, int scale, int inset);

// World pass and viewport share a destination.
// A positive width fixes the horizontal framing at the base resolution. Expand
// adds peripheral space at the same density. Zero preserves the original layout.
OutputLayout worldLayout(const OutputLayout& viewport, glm::ivec2 resolution, int width,
                         int artPixelsPerUnit = 1);
glm::vec2 worldToWindow(const OutputLayout& world, const CameraView& camera, glm::vec3 point);
// Device coordinates are continuous. Use pixel centres for raster picks.
std::optional<glm::ivec2> windowToFramebuffer(const OutputLayout& world, const CameraView& camera,
                                              glm::vec2 point);
std::optional<glm::vec3> windowToWorld(const OutputLayout& world, const CameraView& camera,
                                       glm::vec2 point, float z);

// Maps a point in window pixels (top-left origin, y down) to target pixels (same convention).
// The pixel under window pixel (x, y) is floor(windowToTarget(layout, {x + 0.5, y + 0.5})).
// Picking and the mouse use this (§9.12).
glm::vec2 windowToTarget(const OutputLayout& layout, glm::vec2 windowPos);

// "integer-letterbox", "integer-expand" or "fit" (the names §9.12 uses).
std::string_view scaleModeName(ScaleMode mode);
std::optional<ScaleMode> parseScaleMode(std::string_view name);

} // namespace obskur::render
