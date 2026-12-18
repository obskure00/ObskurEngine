#include "render/palette.hpp"

#include "core/color.hpp"
#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <glm/vec4.hpp>

#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace obskur::render {
namespace {

const std::map<std::string_view, std::string_view> kShaders{
    {"render/fullscreen.vert", R"(
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)"},
    // The same maths as core/color.cpp.
    {"render/color.glsl", R"(
vec3 obskurSrgbDecode(vec3 c) {
    vec3 lo = c / 12.92;
    vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(lo, hi, step(vec3(0.04045), c));
}
vec3 obskurLinearToOklab(vec3 c) {
    float l = 0.4122214708 * c.r + 0.5363325363 * c.g + 0.0514459929 * c.b;
    float m = 0.2119034982 * c.r + 0.6806995451 * c.g + 0.1073969566 * c.b;
    float s = 0.0883024619 * c.r + 0.2817188376 * c.g + 0.6299787005 * c.b;
    vec3 lms = pow(max(vec3(l, m, s), vec3(0.0)), vec3(1.0 / 3.0));
    return vec3(0.2104542553 * lms.x + 0.7936177850 * lms.y - 0.0040720468 * lms.z,
                1.9779984951 * lms.x - 2.4285922050 * lms.y + 0.4505937099 * lms.z,
                0.0259040371 * lms.x + 0.7827717662 * lms.y - 0.8086757660 * lms.z);
}
)"},
    {"render/palette_lut.frag", R"(
#include "render/color.glsl"
layout(std140) uniform Palette {
    vec4 uColors[512]; // per colour: OKLab, then sRGB 0–1
};
uniform int uCount;
uniform int uSlice;
layout(location = 0) out vec4 oColor;
void main() {
    vec3 srgb = vec3(ivec3(ivec2(gl_FragCoord.xy), uSlice)) / 63.0;
    vec3 lab = obskurLinearToOklab(obskurSrgbDecode(srgb));
    int best = 0;
    float bestDistance = 1e30;
    for (int i = 0; i < uCount; ++i) {
        vec3 d = uColors[i * 2].xyz - lab;
        float distance = dot(d, d);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    oColor = vec4(uColors[best * 2 + 1].rgb, 1.0);
}
)"},
};

std::optional<std::string> builtin(std::string_view path) {
    const auto it = kShaders.find(path);
    if (it == kShaders.end()) return std::nullopt;
    return std::string(it->second);
}

constexpr std::uint32_t kPaletteBinding = 5;

} // namespace

std::unique_ptr<PaletteLut> PaletteLut::create(std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) { return builtin(path); };
    auto vs = gfx::preprocessShader("render/fullscreen.vert", load,
                                    {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    auto fs = gfx::preprocessShader("render/palette_lut.frag", load,
                                    {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return nullptr;
    }
    auto program = gfx::Program::build("palette LUT", *vs.shader, *fs.shader, error);
    if (!program) return nullptr;
    auto p = std::unique_ptr<PaletteLut>(new PaletteLut());
    p->program_ = std::move(*program);
    p->program_.setUniformBlock("Palette", kPaletteBinding);
    p->lut_ = gfx::Texture3D::create({.size = glm::ivec3(kPaletteLutSize),
                                      .label = "palette LUT",
                                      .group = gfx::TextureGroup::Palette});
    p->target_ = gfx::Framebuffer::create("palette LUT");
    p->colors_ = gfx::Buffer::create(assets::kMaxPaletteColors * 2 * sizeof(glm::vec4), nullptr,
                                     gfx::BufferUsage::Dynamic, "palette");
    p->empty_ = gfx::VertexArray::create("palette LUT triangle");
    return p;
}

void PaletteLut::build(const assets::Palette& palette) {
    palette_ = palette;
    const std::size_t count = std::min(palette.colors.size(), assets::kMaxPaletteColors);
    if (count == 0) return;
    const gfx::DebugGroup group("palette LUT");
    std::vector<glm::vec4> data;
    data.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        const glm::vec3 srgb = glm::vec3(palette.colors[i]) / 255.0f;
        data.emplace_back(color::linearToOklab(color::srgbDecode(srgb)), 0.0f);
        data.emplace_back(srgb, 1.0f);
    }
    colors_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    gfx::state::bindUniformBuffer(kPaletteBinding, colors_.id());
    gfx::state::setScissor(std::nullopt);
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(false);
    gfx::state::setDepthWrite(false);
    program_.setInt("uCount", static_cast<int>(count));
    for (int z = 0; z < kPaletteLutSize; ++z) {
        target_.attachColorLayer(0, lut_, z);
        gfx::setViewport(glm::ivec2(kPaletteLutSize));
        program_.setInt("uSlice", z);
        program_.bind();
        gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    }
}

} // namespace obskur::render
