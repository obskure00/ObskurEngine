#include "render/gbuffer.hpp"

#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <map>
#include <utility>

namespace obskur::render {
namespace {

const std::map<std::string_view, std::string_view> kShaders{
    {"render/fullscreen.vert", R"(
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)"},
    // The exact piecewise sRGB curves (§9.11). Both branches are evaluated; the inputs keep pow's
    // base non-negative.
    {"render/srgb.glsl", R"(
vec3 obskurSrgbDecode(vec3 c) {
    vec3 lo = c / 12.92;
    vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(lo, hi, step(vec3(0.04045), c));
}
vec3 obskurSrgbEncode(vec3 l) {
    l = clamp(l, 0.0, 1.0);
    vec3 lo = l * 12.92;
    vec3 hi = 1.055 * pow(l, vec3(1.0 / 2.4)) - 0.055;
    return mix(lo, hi, step(vec3(0.0031308), l));
}
)"},
    // Pass 3 (§9.7): hemisphere ambient and the sun from the G-buffer normal. Point lights,
    // shadows and banding join here later.
    {"render/lighting.frag", R"(
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;
uniform vec3 uSky;
uniform vec3 uGround;
uniform vec3 uSunDirection;
uniform vec3 uSun;
uniform float uWrap;
layout(location = 0) out vec4 oLight;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (texelFetch(uAlbedo, p, 0).a > 0.999) { // unlit material
        oLight = vec4(1.0);
        return;
    }
    vec3 n = normalize(texelFetch(uNormal, p, 0).rgb * 2.0 - 1.0);
    vec3 light = mix(uGround, uSky, n.z * 0.5 + 0.5);
    float lambert = max((dot(n, uSunDirection) + uWrap) / (1.0 + uWrap), 0.0);
    oLight = vec4(light + uSun * lambert, 1.0);
}
)"},
    // Pass 4 (§9.5): A × L + E in linear space. Banding (M5.5) and the shadow term S (M6) join
    // here later.
    {"render/composite.frag", R"(
#include "render/srgb.glsl"
uniform sampler2D uAlbedo;
uniform sampler2D uLight;
uniform sampler2D uEmissive;
layout(location = 0) out vec4 oColor;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 albedo = obskurSrgbDecode(texelFetch(uAlbedo, p, 0).rgb);
    vec3 light = texelFetch(uLight, p, 0).rgb;
    vec3 emissive = obskurSrgbDecode(texelFetch(uEmissive, p, 0).rgb);
    oColor = vec4(albedo * light + emissive, 1.0);
}
)"},
    // Linear C to sRGB codes, rounded to the nearest of 256 so the unorm store is exact.
    {"render/resolve.frag", R"(
#include "render/srgb.glsl"
uniform sampler2D uColor;
layout(location = 0) out vec4 oColor;
void main() {
    vec3 c = texelFetch(uColor, ivec2(gl_FragCoord.xy), 0).rgb;
    oColor = vec4(floor(obskurSrgbEncode(c) * 255.0 + 0.5) / 255.0, 1.0);
}
)"},
};

std::optional<gfx::Program> build(std::string_view frag, std::string_view label,
                                  std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) {
        return GBuffer::builtinShader(path);
    };
    auto vs = gfx::preprocessShader("render/fullscreen.vert", load,
                                    {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    auto fs =
        gfx::preprocessShader(frag, load, {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return std::nullopt;
    }
    return gfx::Program::build(label, *vs.shader, *fs.shader, error);
}

void fullscreenState() {
    gfx::state::setScissor(std::nullopt);
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(false);
}

} // namespace

std::optional<std::string> GBuffer::builtinShader(std::string_view path) {
    const auto it = kShaders.find(path);
    if (it == kShaders.end()) return std::nullopt;
    return std::string(it->second);
}

std::unique_ptr<GBuffer> GBuffer::create(std::string* error) {
    auto lighting = build("render/lighting.frag", "lighting", error);
    if (!lighting) return nullptr;
    auto composite = build("render/composite.frag", "composite", error);
    if (!composite) return nullptr;
    auto resolve = build("render/resolve.frag", "resolve", error);
    if (!resolve) return nullptr;
    auto g = std::unique_ptr<GBuffer>(new GBuffer());
    g->lighting_ = std::move(*lighting);
    g->lighting_.setSampler("uAlbedo", 0);
    g->lighting_.setSampler("uNormal", 1);
    g->composite_ = std::move(*composite);
    g->resolve_ = std::move(*resolve);
    g->composite_.setSampler("uAlbedo", 0);
    g->composite_.setSampler("uLight", 1);
    g->composite_.setSampler("uEmissive", 2);
    g->resolve_.setSampler("uColor", 0);
    g->empty_ = gfx::VertexArray::create("fullscreen triangle");
    return g;
}

void GBuffer::ensure(glm::ivec2 size, const gfx::Texture& depth) {
    if (geometry_ && albedo_.size() == size && depthId_ == depth.id()) return;
    geometry_ = {}; // framebuffers go before the textures they reference
    lightTarget_ = {};
    colorTarget_ = {};
    albedo_ = gfx::Texture::create2D({.size = size, .label = "G-buffer A"});
    normal_ = gfx::Texture::create2D({.size = size, .label = "G-buffer N"});
    emissive_ = gfx::Texture::create2D({.size = size, .label = "G-buffer E"});
    light_ = gfx::Texture::create2D(
        {.size = size, .format = gfx::TextureFormat::RGBA16F, .label = "light L"});
    color_ = gfx::Texture::create2D(
        {.size = size, .format = gfx::TextureFormat::RGBA16F, .label = "composite C"});
    depthId_ = depth.id();
    geometry_ = gfx::Framebuffer::create("G-buffer");
    geometry_.attachColor(0, albedo_);
    geometry_.attachColor(1, normal_);
    geometry_.attachColor(2, emissive_);
    geometry_.attachDepth(depth);
    lightTarget_ = gfx::Framebuffer::create("light");
    lightTarget_.attachColor(0, light_);
    colorTarget_ = gfx::Framebuffer::create("composite");
    colorTarget_.attachColor(0, color_);
}

assets::Image GBuffer::read(std::uint32_t target) const {
    geometry_.setReadBuffer(target);
    assets::Image image = gfx::readImage(size());
    geometry_.setReadBuffer(0);
    return image;
}

void GBuffer::beginGeometry(const glm::vec4& background) {
    geometry_.bind();
    gfx::setViewport(size());
    gfx::clearBuffer(0, {background.r, background.g, background.b, 1.0f}); // unlit
    gfx::clearBuffer(1, kDefaultNormalTexel);
    gfx::clearBuffer(2, glm::vec4(0.0f));
    gfx::clearDepth(1.0f);
}

void GBuffer::fillLight(const glm::vec3& light) {
    const gfx::DebugGroup group("lighting");
    lightTarget_.bind();
    gfx::setViewport(size());
    gfx::clearBuffer(0, glm::vec4(light, 1.0f));
}

void GBuffer::light(const SceneLight& light) {
    const gfx::DebugGroup group("lighting");
    lightTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    lighting_.setVec3("uSky", light.sky);
    lighting_.setVec3("uGround", light.ground);
    lighting_.setVec3("uSunDirection", light.sunDirection);
    lighting_.setVec3("uSun", light.sun);
    lighting_.setFloat("uWrap", light.wrap);
    lighting_.bind();
    albedo_.bind(0);
    normal_.bind(1);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

void GBuffer::composite() {
    const gfx::DebugGroup group("composite");
    colorTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    composite_.bind();
    albedo_.bind(0);
    light_.bind(1);
    emissive_.bind(2);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

void GBuffer::resolve() {
    const gfx::DebugGroup group("resolve");
    fullscreenState();
    resolve_.bind();
    color_.bind(0);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

} // namespace obskur::render
