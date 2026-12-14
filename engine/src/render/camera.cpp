#include "render/camera.hpp"

#include <glm/common.hpp>

#include <cmath>

namespace obskur::render {
namespace {

int positiveMod(int v, int m) {
    const int r = v % m;
    return r < 0 ? r + m : r;
}

} // namespace

CameraView snapCamera(glm::vec2 camera, glm::ivec2 view, CameraMode mode) {
    CameraView v;
    if (mode == CameraMode::Smooth) {
        const glm::vec2 base = glm::floor(camera);
        v.margin = 1;
        v.origin = glm::ivec2(base) - v.margin;
        v.fraction = camera - base;
        // floor(x) for x just below an integer can leave x − floor(x) rounded up to 1.0f.
        for (int i = 0; i < 2; ++i) {
            if (v.fraction[i] >= 1.0f) {
                v.fraction[i] = 0.0f;
                ++v.origin[i];
            }
        }
    } else {
        // Round half up, the same way for negative positions: floor(x + 0.5).
        v.origin = glm::ivec2(glm::floor(camera + 0.5f));
    }
    v.framebufferSize = view + 2 * v.margin;
    v.ditherOrigin = {positiveMod(v.origin.x, kDitherPeriod),
                      positiveMod(v.origin.y, kDitherPeriod)};
    return v;
}

glm::vec2 upscaleShift(const CameraView& view, glm::vec2 scale) {
    const auto m = static_cast<float>(view.margin);
    return {scale.x * (m + view.fraction.x), scale.y * (m - view.fraction.y)};
}

glm::ivec2 upscaleShiftInteger(const CameraView& view, int scale) {
    const glm::vec2 s = upscaleShift(view, glm::vec2(static_cast<float>(scale)));
    return {static_cast<int>(std::lround(s.x)), static_cast<int>(std::lround(s.y))};
}

std::string_view cameraModeName(CameraMode mode) {
    return mode == CameraMode::Smooth ? "smooth" : "pixel";
}

std::optional<CameraMode> parseCameraMode(std::string_view name) {
    if (name == "pixel") return CameraMode::Pixel;
    if (name == "smooth") return CameraMode::Smooth;
    return std::nullopt;
}

} // namespace obskur::render
