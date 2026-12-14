#include "render/atlas_blit.hpp"

#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace obskur::render {
namespace {

// Built-in shaders, like the upscale pass's (render/output.cpp). Positions and texel coordinates
// are integer uniforms.
const std::map<std::string_view, std::string_view> kShaders{
    // uDest: the region's bottom-left corner and size in target pixels (GL convention, y up).
    {"render/atlas_blit.vert", R"(
uniform ivec4 uDest;
uniform ivec2 uTarget;
void main() {
    ivec2 corner = ivec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 p = vec2(uDest.xy + corner * uDest.zw);
    gl_Position = vec4(p / vec2(uTarget) * 2.0 - 1.0, 0.0, 1.0);
}
)"},
    // uSource: the region's top-left texel and page. Atlas pages store image rows top to bottom,
    // so the fragment's row from the top of the region selects the texel row. Integer maths and
    // texelFetch only: the texel under each pixel is copied exactly (§9.4: GL_NEAREST, no mips).
    {"render/atlas_blit.frag", R"(
uniform sampler2DArray uPages;
uniform ivec4 uDest;
uniform ivec3 uSource;
layout(location = 0) out vec4 oColor;
void main() {
    ivec2 size = uDest.zw;
    ivec2 p = ivec2(gl_FragCoord.xy) - uDest.xy;
    ivec3 src = uSource;
    vec4 texel = texelFetch(uPages, ivec3(src.x + p.x, src.y + (size.y - 1 - p.y), src.z), 0);
    if (texel.a == 0.0) discard;
    oColor = texel;
}
)"},
};

} // namespace

std::unique_ptr<AtlasBlit> AtlasBlit::create(std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) -> std::optional<std::string> {
        const auto it = kShaders.find(path);
        if (it == kShaders.end()) return std::nullopt;
        return std::string(it->second);
    };
    auto vs = gfx::preprocessShader("render/atlas_blit.vert", load,
                                    {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    auto fs = gfx::preprocessShader("render/atlas_blit.frag", load,
                                    {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return nullptr;
    }
    auto program = gfx::Program::build("atlas blit", *vs.shader, *fs.shader, error);
    if (!program) return nullptr;

    auto blit = std::unique_ptr<AtlasBlit>(new AtlasBlit());
    blit->program_ = std::move(*program);
    blit->program_.setSampler("uPages", 0);
    blit->empty_ = gfx::VertexArray::create("atlas blit quad");
    return blit;
}

void AtlasBlit::draw(const gfx::TextureArray& pages, const AtlasRegion& region, glm::ivec2 pos,
                     glm::ivec2 target) const {
    if (!pages || region.size.x <= 0 || region.size.y <= 0) return;
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(false);
    gfx::state::setScissor(std::nullopt);
    // Top-left, y-down position to GL's bottom-left origin.
    const glm::ivec2 bottomLeft{pos.x, target.y - pos.y - region.size.y};
    program_.setIVec4("uDest", {bottomLeft, region.size});
    program_.setIVec2("uTarget", target);
    program_.setIVec3("uSource", {region.pos, region.page});
    pages.bind(0);
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4);
}

} // namespace obskur::render
