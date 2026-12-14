#pragma once

// Camera snapping (ARCHITECTURE.md §4.7, roadmap M1.5). A pure function of the camera position,
// the view size and the camera mode, so the headless unit tests cover it.
//
// The camera position is the world point, in world pixels (1 art texel = 1 pixel, y down), at
// the top-left corner of the view. The view is the W×H low-resolution target that the upscale
// pass presents (OutputLayout::targetSize).
//
// - pixel: the camera snaps to the nearest whole pixel; the framebuffer is the view.
// - smooth: the framebuffer is (W+2)×(H+2) with a one-pixel margin, rendered at floor(cam) − 1;
//   the upscale pass shifts it by frac(cam) in window pixels, so the world scrolls smoothly while
//   every art pixel stays a whole number of window pixels wide.

#include <obskur/app.hpp>

#include <glm/vec2.hpp>

#include <optional>
#include <string_view>

namespace obskur::render {

// Size of the ordered-dither pattern the palette pass will use (§9.5 pass 10). The dither origin
// is given modulo this, so it stays small whatever the camera position.
inline constexpr int kDitherPeriod = 8;

struct CameraView {
    // The world pixel drawn at framebuffer pixel (0, 0). World content at world pixel w lands on
    // framebuffer pixel w − origin.
    glm::ivec2 origin{0, 0};
    // The framebuffer to render: the view, plus the smooth margin on each side.
    glm::ivec2 framebufferSize{0, 0};
    // Framebuffer pixels around the view on each side: 0 (pixel) or 1 (smooth).
    int margin = 0;
    // frac(cam) in [0, 1) on each axis: how far the upscale pass shifts the framebuffer. Always
    // 0 in pixel mode.
    glm::vec2 fraction{0.0f, 0.0f};
    // The world-anchored dither origin (§4.7): (origin mod kDitherPeriod), non-negative. A
    // dither shader indexes its pattern with (framebuffer pixel + ditherOrigin) mod period, so
    // the pattern sticks to the world and never crawls when the camera scrolls.
    glm::ivec2 ditherOrigin{0, 0};

    // The framebuffer pixel a whole world pixel lands on.
    glm::ivec2 worldToFramebuffer(glm::ivec2 world) const { return world - origin; }
    bool operator==(const CameraView&) const = default;
};

// Snaps the camera. camera is the world point at the view's top-left corner; view is the
// target size (at least 1×1 is assumed).
CameraView snapCamera(glm::vec2 camera, glm::ivec2 view, CameraMode mode);

// The view's top-left corner for a camera centred on `centre` (Engine's Camera, §4.7): the
// centre sits at pixel view / 2 (rounded down), so with an odd size the extra column or row is
// on the right or bottom. Growing the view (integer-expand) keeps the centre where it is.
inline glm::vec2 cameraTopLeft(glm::vec2 centre, glm::ivec2 view) {
    return centre - glm::vec2(view / 2);
}

// The upscale pass's shift, in window pixels, for a framebuffer presented at `scale` window
// pixels per texel (§9.5 pass 11). It is added to the window position, measured from the
// destination's bottom-left corner (GL convention, y up), before dividing by the scale:
// texel = (q + shift) / scale. Pixel mode gives 0. Smooth mode skips the margin and moves the
// view by frac(cam): x by margin + frac.x texels, y (up) by margin − frac.y texels.
glm::vec2 upscaleShift(const CameraView& view, glm::vec2 scale);
// The same shift rounded to whole window pixels, for the integer upscale: the copy stays exact
// (every texel covers scale × scale window pixels) and scrolls in steps of one window pixel.
glm::ivec2 upscaleShiftInteger(const CameraView& view, int scale);

// "pixel" or "smooth" (the names §4.7 uses).
std::string_view cameraModeName(CameraMode mode);
std::optional<CameraMode> parseCameraMode(std::string_view name);

} // namespace obskur::render
