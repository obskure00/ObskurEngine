#include "render/ui_renderer.hpp"

#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <cstddef>
#include <optional>
#include <utility>

namespace obskur::render {
namespace {

static_assert(sizeof(ui::Quad) == 40, "the instance layout below follows ui::Quad");

constexpr std::string_view kVertex = R"(
layout(location = 0) in ivec4 aDst;
layout(location = 1) in ivec4 aSrc;
layout(location = 2) in vec4 aColour;
uniform ivec2 uTarget;
flat out ivec4 vDst;
flat out ivec4 vSrc;
flat out vec4 vColour;
void main() {
    ivec2 corner = ivec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 p = vec2(aDst.xy + corner * aDst.zw); // target pixels, y down
    gl_Position = vec4(p.x / float(uTarget.x) * 2.0 - 1.0, 1.0 - p.y / float(uTarget.y) * 2.0,
                       0.0, 1.0);
    vDst = aDst;
    vSrc = aSrc;
    vColour = aColour;
}
)";

// Each pixel takes the texel under it: integer maths only, so stretched quads (9-slice edges,
// bars) repeat whole texels and 1:1 quads copy exactly.
constexpr std::string_view kFragment = R"(
uniform sampler2D uTexture;
uniform ivec2 uTarget;
flat in ivec4 vDst;
flat in ivec4 vSrc;
flat in vec4 vColour;
layout(location = 0) out vec4 oColour;
void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    px.y = uTarget.y - 1 - px.y;
    ivec2 local = clamp(px - vDst.xy, ivec2(0), vDst.zw - 1);
    ivec2 t = vSrc.xy + (local * vSrc.zw) / vDst.zw;
    vec4 c = texelFetch(uTexture, t, 0) * vColour;
    oColour = vec4(c.rgb * c.a, c.a);
}
)";

} // namespace

std::unique_ptr<UiRenderer> UiRenderer::create(std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) -> std::optional<std::string> {
        if (path == "render/ui.vert") return std::string(kVertex);
        if (path == "render/ui.frag") return std::string(kFragment);
        return std::nullopt;
    };
    auto vs = gfx::preprocessShader("render/ui.vert", load,
                                    {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    auto fs = gfx::preprocessShader("render/ui.frag", load,
                                    {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return nullptr;
    }
    auto program = gfx::Program::build("ui quads", *vs.shader, *fs.shader, error);
    if (!program) return nullptr;
    auto r = std::unique_ptr<UiRenderer>(new UiRenderer());
    r->program_ = std::move(*program);
    r->program_.setSampler("uTexture", 0);
    r->vao_ = gfx::VertexArray::create("ui quads");
    const assets::Image white(1, 1, {255, 255, 255, 255});
    r->addTexture(white, "ui white");
    return r;
}

ui::TextureId UiRenderer::addTexture(const assets::Image& image, std::string_view label) {
    textures_.push_back(gfx::Texture::create2D(
        {.size = {image.width, image.height}, .label = label}, image.pixels.data()));
    return static_cast<ui::TextureId>(textures_.size() - 1);
}

void UiRenderer::updateTexture(ui::TextureId id, const assets::Image& image) {
    if (id == ui::kWhiteTexture || id >= textures_.size()) return;
    textures_[id] = gfx::Texture::create2D(
        {.size = {image.width, image.height}, .label = "ui texture"}, image.pixels.data());
}

glm::ivec2 UiRenderer::textureSize(ui::TextureId id) const {
    return id < textures_.size() ? textures_[id].size() : glm::ivec2{0, 0};
}

void UiRenderer::render(const ui::DrawList& list, glm::ivec2 size) {
    const gfx::DebugGroup group("ui");
    if (!target_ || colour_.size() != size) {
        target_ = {};
        colour_ = gfx::Texture::create2D({.size = size, .label = "ui target"});
        target_ = gfx::Framebuffer::create("ui target");
        target_.attachColor(0, colour_);
    }
    target_.bind();
    gfx::setViewport(size);
    gfx::state::setScissor(std::nullopt);
    gfx::state::setDepthTest(false);
    gfx::clear({0.0f, 0.0f, 0.0f, 0.0f});
    lastDraws_ = 0;
    const auto quads = list.quads();
    if (quads.empty()) return;

    const std::size_t bytes = quads.size_bytes();
    if (instances_.size() < bytes) {
        instances_ =
            gfx::Buffer::create(bytes * 2, nullptr, gfx::BufferUsage::Stream, "ui instances");
    }
    instances_.upload(0, quads.data(), bytes);
    gfx::state::setBlend(gfx::BlendMode::Premultiplied);
    program_.bind();
    program_.setIVec2("uTarget", size);

    std::size_t first = 0;
    while (first < quads.size()) {
        std::size_t end = first + 1;
        while (end < quads.size() && quads[end].texture == quads[first].texture) ++end;
        const ui::TextureId id =
            quads[first].texture < textures_.size() ? quads[first].texture : ui::kWhiteTexture;
        const std::size_t base = first * sizeof(ui::Quad);
        constexpr auto stride = static_cast<std::uint32_t>(sizeof(ui::Quad));
        vao_.setAttribute(instances_, {.location = 0,
                                       .components = 4,
                                       .type = gfx::AttribType::I32,
                                       .integer = true,
                                       .stride = stride,
                                       .offset = base + offsetof(ui::Quad, dst),
                                       .divisor = 1});
        vao_.setAttribute(instances_, {.location = 1,
                                       .components = 4,
                                       .type = gfx::AttribType::I32,
                                       .integer = true,
                                       .stride = stride,
                                       .offset = base + offsetof(ui::Quad, src),
                                       .divisor = 1});
        vao_.setAttribute(instances_, {.location = 2,
                                       .components = 4,
                                       .type = gfx::AttribType::U8,
                                       .normalized = true,
                                       .stride = stride,
                                       .offset = base + offsetof(ui::Quad, colour),
                                       .divisor = 1});
        textures_[id].bind(0);
        gfx::draw(vao_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(end - first));
        ++lastDraws_;
        first = end;
    }
    gfx::state::setBlend(gfx::BlendMode::Off);
}

assets::Image UiRenderer::readTarget() const {
    if (!target_) return {};
    target_.bind();
    return gfx::readImage(colour_.size());
}

} // namespace obskur::render
