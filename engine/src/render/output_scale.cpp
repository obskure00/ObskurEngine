#include "render/output_scale.hpp"

#include "core/projection.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::render {
namespace {

// Rounds toward negative infinity, unlike C++'s / which truncates toward zero.
int floorDiv(int a, int b) {
    const int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int ceilDiv(int a, int b) {
    return -floorDiv(-a, b);
}

// Centres a span of `size` in `room`; the odd pixel goes to the far side.
int centre(int room, int size) {
    return floorDiv(room - size, 2);
}

WindowRect centred(glm::ivec2 window, glm::ivec2 size) {
    return {.pos = {centre(window.x, size.x), centre(window.y, size.y)}, .size = size};
}

} // namespace

OutputLayout computeOutputLayout(glm::ivec2 base, glm::ivec2 window, ScaleMode mode) {
    base = glm::clamp(base, glm::ivec2(1), glm::ivec2(kMaxTargetSize));

    OutputLayout layout;
    layout.targetSize = base;
    if (window.x <= 0 || window.y <= 0) return layout; // minimised: nothing is visible

    const int s = std::max(1, std::min(window.x / base.x, window.y / base.y));
    layout.integerScale = s;
    layout.scale = glm::vec2(float(s));

    switch (mode) {
    case ScaleMode::IntegerLetterbox:
        layout.dest = centred(window, base * s);
        break;
    case ScaleMode::IntegerExpand: {
        const glm::ivec2 grown{ceilDiv(window.x, s), ceilDiv(window.y, s)};
        layout.targetSize = glm::clamp(grown, base, glm::ivec2(kMaxTargetSize));
        layout.dest = centred(window, layout.targetSize * s);
        break;
    }
    case ScaleMode::Fit: {
        const double real = std::min(double(window.x) / base.x, double(window.y) / base.y);
        glm::ivec2 size{int(std::lround(base.x * real)), int(std::lround(base.y * real))};
        size = glm::clamp(size, glm::ivec2(1), window);
        layout.dest = centred(window, size);
        layout.scale = glm::vec2(size) / glm::vec2(base);
        layout.integerScale = std::max(1, int(std::floor(real)));
        break;
    }
    }
    return layout;
}

OutputLayout worldLayout(const OutputLayout& viewport, glm::ivec2 resolution, int width,
                         int artPixelsPerUnit) {
    OutputLayout art = viewport;
    art.artPixelsPerUnit = std::clamp(artPixelsPerUnit, 1, 4);
    if (width <= 0) return art;
    const int base = std::clamp(resolution.x, 1, kMaxTargetSize);
    width = std::min(width, kMaxTargetSize) * art.artPixelsPerUnit;
    if (width == base) return art;
    // Round to the nearest complete sample. Use the same ratio for both axes.
    art.targetSize = glm::clamp((viewport.targetSize * width + base / 2) / base, glm::ivec2(1),
                                glm::ivec2(kMaxTargetSize));
    if (art.dest.size.x > 0 && art.dest.size.y > 0) {
        art.scale = glm::vec2(art.dest.size) / glm::vec2(art.targetSize);
        art.integerScale = std::max(
            1, std::min(art.dest.size.x / art.targetSize.x, art.dest.size.y / art.targetSize.y));
    }
    return art;
}

namespace {
// Match Output::upscale, including GL's bottom-up Y and the integer shader's
// rounded subpixel shift. Top-left coordinates include the camera's guard band.
glm::vec2 sourceShift(const OutputLayout& world, const CameraView& camera) {
    const glm::vec2 gl = world.exact() ? glm::vec2(upscaleShiftInteger(camera, world.integerScale))
                                       : upscaleShift(camera, world.scale);
    return {gl.x, 2.0f * float(camera.margin) * world.scale.y - gl.y};
}

std::optional<glm::vec2> sourcePoint(const OutputLayout& world, const CameraView& camera,
                                     glm::vec2 point) {
    const auto p = point - glm::vec2(world.dest.pos);
    if (!(p.x >= 0 && p.y >= 0 && p.x < float(world.dest.size.x) && p.y < float(world.dest.size.y)))
        return std::nullopt;
    return (p + sourceShift(world, camera)) / world.scale;
}
} // namespace

glm::vec2 worldToWindow(const OutputLayout& world, const CameraView& camera, glm::vec3 point) {
    return glm::vec2(world.dest.pos) +
           (project(point) * float(world.artPixelsPerUnit) - glm::vec2(camera.origin)) *
               world.scale -
           sourceShift(world, camera);
}

std::optional<glm::ivec2> windowToFramebuffer(const OutputLayout& world, const CameraView& camera,
                                              glm::vec2 point) {
    auto p = sourcePoint(world, camera, point);
    if (!p) return std::nullopt;
    return glm::ivec2(glm::floor(*p));
}

std::optional<glm::vec3> windowToWorld(const OutputLayout& world, const CameraView& camera,
                                       glm::vec2 point, float z) {
    auto p = sourcePoint(world, camera, point);
    if (!p || !std::isfinite(z)) return std::nullopt;
    const auto projected = (*p + glm::vec2(camera.origin)) / float(world.artPixelsPerUnit);
    const float mid = projected.y + z;
    return glm::vec3{mid + projected.x * .5f, mid - projected.x * .5f, z};
}

glm::vec2 windowToTarget(const OutputLayout& layout, glm::vec2 windowPos) {
    return (windowPos - glm::vec2(layout.dest.pos)) / layout.scale;
}

std::string_view scaleModeName(ScaleMode mode) {
    switch (mode) {
    case ScaleMode::IntegerLetterbox:
        return "integer-letterbox";
    case ScaleMode::IntegerExpand:
        return "integer-expand";
    case ScaleMode::Fit:
        return "fit";
    }
    return "unknown";
}

std::optional<ScaleMode> parseScaleMode(std::string_view name) {
    for (ScaleMode mode : {ScaleMode::IntegerLetterbox, ScaleMode::IntegerExpand, ScaleMode::Fit}) {
        if (scaleModeName(mode) == name) return mode;
    }
    return std::nullopt;
}

} // namespace obskur::render
