#include "render/output.hpp"

#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace obskur::render {
namespace {

// Built-in shaders for this pass. They move to files under the shader root with hot reload
// once the asset system exists (M5); the preprocessor rules are the same either way.
const std::map<std::string_view, std::string_view> kShaders{
    // One triangle that covers the viewport; no vertex buffer.
    {"render/fullscreen.vert", R"(
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)"},
    // Pass 11 (§9.12). The viewport is layout.dest; uOrigin is its bottom-left corner and uScale
    // the window pixels per target texel, so p below is the target position under this fragment.
    // Texels are read with texelFetch: the target stays GL_NEAREST (§9.4) and the filter is ours.
    {"render/upscale.frag", R"(
uniform sampler2D uTarget;
uniform vec2 uOrigin;
uniform vec2 uScale;
// The camera shift in window pixels (render/camera.hpp): 0 for the pixel camera; the smooth
// camera's margin and frac(cam) otherwise. Whole pixels in the integer program.
uniform vec2 uShift;
layout(location = 0) out vec4 oColor;

vec4 texel(ivec2 i) {
    return texelFetch(uTarget, clamp(i, ivec2(0), textureSize(uTarget, 0) - 1), 0);
}

void main() {
#ifdef SHARP_BILINEAR
    // Sharp-bilinear: each texel is a flat square of its own colour, and only the outermost
    // window pixel of it blends with the neighbour. Plain bilinear at the edge, nearest inside.
    vec2 p = (gl_FragCoord.xy - uOrigin + uShift) / uScale;
    vec2 cell = floor(p);
    vec2 d = p - cell - 0.5;
    vec2 region = max(0.5 - 0.5 / uScale, 0.0);
    vec2 c = cell + (d - clamp(d, -region, region)) * uScale; // texel-centre coordinates
    vec2 c0 = floor(c);
    vec2 w = c - c0;
    ivec2 i = ivec2(c0);
    oColor = mix(mix(texel(i), texel(i + ivec2(1, 0)), w.x),
                 mix(texel(i + ivec2(0, 1)), texel(i + ivec2(1, 1)), w.x), w.y);
#else
    // Integer scale: an exact copy, every window pixel takes one texel. Integer maths only.
    ivec2 q = ivec2(gl_FragCoord.xy) - ivec2(uOrigin) + ivec2(uShift);
    oColor = texel(q / ivec2(uScale));
#endif
}
)"},
};

std::optional<gfx::Program> buildUpscale(std::vector<gfx::ShaderDefine> defines,
                                         std::string_view label, std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) -> std::optional<std::string> {
        const auto it = kShaders.find(path);
        if (it == kShaders.end()) return std::nullopt;
        return std::string(it->second);
    };
    auto vs = gfx::preprocessShader("render/fullscreen.vert", load,
                                    {.stage = gfx::ShaderStage::Vertex, .defines = defines});
    auto fs = gfx::preprocessShader("render/upscale.frag", load,
                                    {.stage = gfx::ShaderStage::Fragment, .defines = defines});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return std::nullopt;
    }
    return gfx::Program::build(label, *vs.shader, *fs.shader, error);
}

} // namespace

std::unique_ptr<Output> Output::create(std::string* error) {
    auto integer = buildUpscale({}, "upscale integer", error);
    if (!integer) return nullptr;
    auto sharp = buildUpscale({{"SHARP_BILINEAR", ""}}, "upscale sharp-bilinear", error);
    if (!sharp) return nullptr;

    auto output = std::unique_ptr<Output>(new Output());
    output->integer_ = std::move(*integer);
    output->sharp_ = std::move(*sharp);
    output->empty_ = gfx::VertexArray::create("fullscreen triangle");
    for (const gfx::Program* p : {&output->integer_, &output->sharp_}) p->setSampler("uTarget", 0);
    return output;
}

void Output::ensureTarget(glm::ivec2 size) {
    if (target_ && color_.size() == size) return;
    target_ = {}; // the framebuffer goes before the texture it references
    color_ = gfx::Texture::create2D(
        {.size = size, .label = "low-res target", .group = gfx::TextureGroup::Output});
    // 24-bit depth (§4.3): nearness mapped by the depth range, tested GL_LEQUAL.
    depth_ = gfx::Texture::create2D({.size = size,
                                     .format = gfx::TextureFormat::Depth24,
                                     .label = "low-res depth",
                                     .group = gfx::TextureGroup::Output});
    target_ = gfx::Framebuffer::create("low-res target");
    target_.attachColor(0, color_);
    target_.attachDepth(depth_);
}

void Output::beginTarget(glm::ivec2 size) {
    ensureTarget(size);
    target_.bind();
    gfx::setViewport(size);
}

assets::Image Output::readTarget() const {
    target_.bind();
    return gfx::readImage(color_.size());
}

std::vector<float> Output::readTargetDepth() const {
    target_.bind();
    return gfx::readDepth(depth_.size());
}

void Output::upscale(const OutputLayout& layout, glm::ivec2 window, const CameraView& camera) {
    const gfx::DebugGroup group("upscale");
    gfx::bindDefaultFramebuffer();
    gfx::setViewport(window);
    gfx::clear(kLetterboxColor);
    if (layout.dest.size.x <= 0 || layout.dest.size.y <= 0) return;

    // dest is top-left, y down; GL wants the bottom-left corner.
    const glm::ivec2 origin{layout.dest.pos.x, window.y - layout.dest.pos.y - layout.dest.size.y};
    gfx::state::setViewport({.pos = origin, .size = layout.dest.size});
    gfx::state::setScissor(std::nullopt);
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(false);

    const bool exact = layout.exact();
    const gfx::Program& program = exact ? integer_ : sharp_;
    program.setVec2("uOrigin", glm::vec2(origin));
    program.setVec2("uScale", layout.scale);
    program.setVec2("uShift", exact ? glm::vec2(upscaleShiftInteger(camera, layout.integerScale))
                                    : upscaleShift(camera, layout.scale));
    color_.bind(0);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

void Output::overlay(const OutputLayout& layout, glm::ivec2 window, const gfx::Texture& ui,
                     WindowRect clip) {
    const gfx::DebugGroup group("ui overlay");
    if (layout.dest.size.x <= 0 || layout.dest.size.y <= 0) return;
    gfx::bindDefaultFramebuffer();
    const glm::ivec2 origin{layout.dest.pos.x, window.y - layout.dest.pos.y - layout.dest.size.y};
    gfx::state::setViewport({.pos = origin, .size = layout.dest.size});
    // An integer grid can overhang the game by part of one UI pixel.
    gfx::state::setScissor(
        gfx::IRect{.pos = {clip.pos.x, window.y - clip.pos.y - clip.size.y}, .size = clip.size});
    gfx::state::setBlend(gfx::BlendMode::Premultiplied);
    gfx::state::setDepthTest(false);
    const gfx::Program& program = layout.exact() ? integer_ : sharp_;
    program.setVec2("uOrigin", glm::vec2(origin));
    program.setVec2("uScale", layout.scale);
    program.setVec2("uShift", glm::vec2(0.0f));
    ui.bind(0);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    gfx::state::setScissor(std::nullopt);
    gfx::state::setBlend(gfx::BlendMode::Off);
}

} // namespace obskur::render
