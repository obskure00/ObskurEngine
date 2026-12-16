#pragma once

// The low-resolution target and the upscale pass (ARCHITECTURE.md §9.5 pass 11, §9.12, roadmap
// M1.2). The game frame renders into a W×H colour target where 1 art texel = 1 pixel; the upscale
// pass then draws it into the window: an exact texel copy at an integer scale, or a sharp-
// bilinear filter for fit. Goldens read the target before this pass, so they do not depend on the
// window size or the scale mode.

#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "render/camera.hpp"
#include "render/output_scale.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <memory>
#include <string>
#include <vector>

namespace obskur::render {

// Bar colour around the target when it does not cover the window.
inline constexpr glm::vec4 kLetterboxColor{0.0f, 0.0f, 0.0f, 1.0f};

class Output {
public:
    // Builds the upscale programs. Needs a current GL 3.3 context. Returns nullptr and puts the
    // reason into *error on failure.
    static std::unique_ptr<Output> create(std::string* error);

    // Makes the target `size`, re-creating it only when the size changed.
    void ensureTarget(glm::ivec2 size);

    // Makes the target `size` (re-creating it when the size changed), binds it for drawing and
    // sets the viewport to cover it. size is the camera's framebuffer: layout.targetSize, plus
    // the smooth camera's margin (render/camera.hpp).
    void beginTarget(glm::ivec2 size);

    // Reads the target back: RGBA8, rows top to bottom. Call after beginTarget and drawing.
    assets::Image readTarget() const;
    // Reads the target's depth back: floats in [0, 1], rows top to bottom.
    std::vector<float> readTargetDepth() const;

    // Clears the window framebuffer to the letterbox colour and draws the target into
    // layout.dest. window is the window's size in device pixels. camera shifts the target: the
    // smooth camera's margin is skipped and frac(cam) applied here (§4.7).
    void upscale(const OutputLayout& layout, glm::ivec2 window, const CameraView& camera);

    // Lays a UI target (premultiplied alpha, the view's size) over the window after upscale():
    // the same integer scale (or sharp-bilinear for fit) into layout.dest, but with no camera
    // shift, so the UI stays locked to the screen's pixel grid (§9.12).
    void overlay(const OutputLayout& layout, glm::ivec2 window, const gfx::Texture& ui);

    glm::ivec2 targetSize() const { return color_.size(); }
    const gfx::Texture& targetTexture() const { return color_; }
    // The target's depth: the G-buffer draws into it (render/gbuffer.hpp).
    const gfx::Texture& depthTexture() const { return depth_; }

private:
    Output() = default;

    gfx::Texture color_;
    gfx::Texture depth_; // 24-bit depth (§4.3, roadmap M2.2)
    gfx::Framebuffer target_;
    gfx::VertexArray empty_; // the fullscreen triangle comes from gl_VertexID
    gfx::Program integer_; // texel copy at an integer scale
    gfx::Program sharp_; // sharp-bilinear for fit
};

} // namespace obskur::render
