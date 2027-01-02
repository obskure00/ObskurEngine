#include "render/quad_batcher.hpp"

#include "core/projection_glsl.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"
#include "render/gbuffer.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace obskur::render {
namespace {

// Built-in shaders, like the upscale pass's (render/output.cpp).
const std::map<std::string_view, std::string_view> kShaders{
    // The corner comes from gl_VertexID (a four-vertex strip); the rect is integer and never
    // scaled, so its edges fall exactly on pixel boundaries (§9.3).
    {"render/quad.vert", R"(
#include "core/projection.glsl"
layout(location = 0) in ivec4 aRect;  // x, y, w, h: target pixels, y down
layout(location = 1) in uvec4 aUv;    // texel x, y, w, h; bit 15 of w and h flips
layout(location = 2) in uvec2 aPage;  // page, animFrames
layout(location = 3) in vec3 aPlane;  // nearness plane over projected world coordinates
layout(location = 4) in vec4 aTint;   // RGBA8 unorm
layout(location = 5) in uvec2 aAnim;  // animMs, glow (emissive strength code, render/quad.hpp)
layout(location = 6) in uint aFlags;  // render/quad.hpp: surface kind, kFlagUnlit
layout(location = 7) in uint aPalette; // cycle table (bits 0–7), swap table (8–15), M8.6
uniform ivec2 uTarget;
uniform ivec2 uOffset; // added to every rect: a static chunk's anchor minus the view origin
flat out ivec4 vRect;
flat out ivec4 vUv;
flat out ivec3 vPageFlip;
flat out vec4 vTint;
flat out vec3 vPlane;
flat out ivec2 vAnim; // tile animation: frame count, frame duration in ms
flat out float vGlow; // emissive strength for bloom
flat out int vUnlit;
flat out float vSway; // lean of the top row in pixels (wind sway, M8.2)
flat out int vSwayed; // the rect is padded for sway (M8.2, M8.3)
flat out int vWater;  // kFlagWater (M8.5)
flat out uint vPalette;
flat out int vReveal; // kFlagReveal (M8.7)
flat out int vFlash;  // kFlagFlash (M12.7)
uniform vec2 uOrigin;
// The wind field (sim/fx/wind.hpp) for ground cover, whose lean the GPU works out per frame
// (M8.3): the mean wind, then windGust, the gust clock's phase in turns (seconds · windGustHz,
// wrapped), windGustScale and windSway. Actors bend cover away: xyz foot and radius.
uniform vec2 uWind;
uniform vec4 uGust;
uniform vec4 uBenders[16];
uniform int uBenderCount;
#ifdef TRANSLUCENT
#include "render/translucent_light.glsl"
flat out vec3 vLight;
#endif
#ifdef REFLECTION
flat out int vPad; // the rect's padding for the ripple
#endif
float obskurCoverLean(vec3 foot, float sway, float bend) {
    float speed = length(uWind);
    float along = speed > 1e-4 ? dot(foot.xy, uWind) / speed : (foot.x + foot.y) * 0.70710678;
    float phase = fract(uGust.y - along / max(uGust.z, 1.0));
    vec2 w = uWind * (1.0 + uGust.x * sin(phase * 6.28318530718));
    float lean = sway * (w.x - w.y) / max(uGust.w, 0.01);
    for (int i = 0; i < uBenderCount; ++i) {
        vec4 b = uBenders[i];
        vec2 d = foot.xy - b.xy;
        float dist = length(d);
        if (dist >= b.w || abs(foot.z - b.z) > 16.0) continue;
        float side = (d.x - d.y) >= 0.0 ? 1.0 : -1.0; // across the screen, away from the actor
        lean += side * bend * (1.0 - dist / b.w);
    }
    return lean;
}
void main() {
    ivec2 corner = ivec2(gl_VertexID & 1, gl_VertexID >> 1);
    ivec2 pos = aRect.xy + uOffset;
    vec2 p = vec2(pos + corner * aRect.zw);
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vRect = ivec4(pos, aRect.zw);
    vUv = ivec4(aUv & uvec4(0xFFFFu, 0xFFFFu, 0x7FFFu, 0x7FFFu));
    vPageFlip = ivec3(int(aPage.x), int(aUv.z >> 15u), int(aUv.w >> 15u));
    vTint = aTint;
    vPlane = aPlane;
    vAnim = ivec2(int(aPage.y), int(aAnim.x));
    vGlow = aAnim.y == 0u ? 1.0 : float(aAnim.y - 1u) / 256.0;
    vUnlit = int((aFlags >> 3u) & 1u);
    vWater = int((aFlags >> 5u) & 1u);
    vPalette = aPalette;
    vReveal = int((aFlags >> 6u) & 1u);
    vFlash = int((aFlags >> 7u) & 1u);
    vSway = float(int(aFlags) >> 16) / 16.0;
    vSwayed = (aFlags >> 16u) != 0u || (aFlags & 16u) != 0u ? 1 : 0;
    if ((aFlags & 16u) != 0u) {
        // Ground cover: the stored value is the sway per unit of wind; the lean is worked out here.
        vec2 s = uOrigin + vec2(float(pos.x) + 0.5 * float(aRect.z), float(pos.y + aRect.w) - 0.5);
        vec3 foot = obskurWorldFromNearness(s, obskurPlaneNearness(aPlane, s));
        vSway = obskurCoverLean(foot, vSway, float((aFlags >> 8u) & 255u) / 16.0);
    }
#if defined(REFLECTION)
    // A reflection (M8.5): the plane holds the foot's z and row; lit at the foot.
    vec2 s = uOrigin + vec2(float(pos.x) + 0.5 * float(aRect.z), aPlane.y + 0.5);
    float sum = 2.0 * (s.y + aPlane.x);
    vLight = obskurTranslucentLight(vec3((sum + s.x) * 0.5, (sum - s.x) * 0.5, aPlane.x));
    vPad = int(aAnim.y);
#elif defined(TRANSLUCENT)
    // Lit once per instance (§9.9), at the world point seen at the rect's centre.
    vec2 s = uOrigin + vec2(pos) + 0.5 * vec2(aRect.zw);
    vLight = obskurTranslucentLight(obskurWorldFromNearness(s, obskurPlaneNearness(aPlane, s)));
#endif
}
)"},
    // The light of a translucent instance (§9.9): the same terms as pass 3 (lighting.frag,
    // light.frag) from the same light buffer, for a billboard's default normal. Point and spot
    // lights have no Lambert term, since smoke and glass pass light through rather than face it.
    // uLit = 0 (an unlit environment) gives neutral light.
    {"render/translucent_light.glsl", R"(
layout(std140) uniform Lights {
    vec4 uLights[512]; // as in render/light.vert
};
uniform int uLit;
uniform int uLightCount;
uniform vec3 uSky;
uniform vec3 uGround;
uniform vec3 uSunDirection;
uniform vec3 uSun;
uniform float uWrap;
vec3 obskurTranslucentLight(vec3 p) {
    if (uLit == 0) return vec3(1.0);
    vec3 n = normalize(vec3(0.42, 0.42, 0.8));
    vec3 light = mix(uGround, uSky, n.z * 0.5 + 0.5);
    light += uSun * max((dot(n, uSunDirection) + uWrap) / (1.0 + uWrap), 0.0);
    for (int i = 0; i < uLightCount; ++i) {
        vec4 pr = uLights[i * 4];
        vec4 spot = uLights[i * 4 + 2];
        vec3 toLight = pr.xyz - p;
        float d = length(toLight);
        if (d >= pr.w) continue;
        float x = d / pr.w;
        float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
        float falloff = window * window / (1.0 + uLights[i * 4 + 3].z * x * x);
        if (spot.w > -1.0) {
            vec3 l = toLight / max(d, 1e-4);
            falloff *= smoothstep(spot.w, uLights[i * 4 + 3].x, dot(-l, spot.xyz));
        }
        light += uLights[i * 4 + 1].rgb * falloff;
    }
    return light;
}
)"},
    // The pixel's offset inside the rect selects the texel: integer maths and texelFetch only
    // (§9.4: GL_NEAREST, no mips). A rect larger than its uv size repeats the texels.
    // Depth is the quad's nearness plane evaluated at the pixel centre (§4.3). It is computed
    // here rather than interpolated from the corners, so quads with the same plane give
    // bit-identical depth at a pixel and ties resolve in submission order (§4.7). The alpha
    // discard already rules out early depth tests, so writing gl_FragDepth costs nothing more.
    // Normals (§9.4, §9.6): the tangent-to-world basis from the nearness plane, as in
    // render/surface.hpp.
    {"render/surface.glsl", R"(
mat3 obskurSurfaceBasis(vec3 plane) {
    float dzx = plane.x / 3.0;
    float dzy = (plane.y - 2.0) / 3.0;
    vec3 dx = vec3(dzx + 0.5, dzx - 0.5, dzx);
    vec3 dy = vec3(1.0 + dzy, 1.0 + dzy, dzy);
    vec3 up = normalize(-dy);
    vec3 right = normalize(dx - dot(dx, up) * up);
    return mat3(right, up, cross(up, right));
}
// Without a normal map: the surface's normal; billboards point toward the camera and up.
vec3 obskurDefaultNormal(mat3 basis) {
    if ((basis[2].x + basis[2].y) * 0.70710678 > 0.999) return normalize(vec3(0.42, 0.42, 0.8));
    return basis[2];
}
)"},
    {"render/quad.frag", R"(
#include "core/projection.glsl"
#include "render/surface.glsl"
uniform sampler2DArray uPages;
// The parallel material arrays (§9.4), same pages and layout as uPages. Materials: RGB a
// tangent-space normal (0, 0, 0: none, use the analytic normal), alpha the depth offset Δ + 128
// (§4.6). Emissive: RGB emissive, alpha specular strength. uMaps: 1 = materials bound,
// 2 = emissive bound.
uniform sampler2DArray uMaterials;
uniform sampler2DArray uEmissive;
uniform int uMaps;
uniform ivec2 uTarget;
uniform vec2 uOrigin; // projected world point at the framebuffer's top-left corner
uniform vec2 uRange;  // depth range: nMin, nMax
uniform float uFlashIntensity;
uniform int uTimeMs;  // animation clock (§10.4)
flat in ivec4 vRect;
flat in ivec4 vUv;
flat in ivec3 vPageFlip;
flat in vec4 vTint;
flat in vec3 vPlane;
flat in ivec2 vAnim;
flat in float vGlow;
flat in int vUnlit;
flat in float vSway;
flat in int vSwayed;
flat in int vWater;
flat in uint vPalette;
flat in int vReveal;
flat in int vFlash;
// Occlusion reveal (§4.6, M8.7): centre (target pixels), radius, strength; the focus nearness.
uniform int uRevealOn;
uniform vec4 uReveal;
uniform float uRevealNearness;
bool obskurRevealed(ivec2 pixel, float n) {
    if (vReveal == 0 || uRevealOn == 0 || n <= uRevealNearness) return false;
    float r = length(vec2(pixel) + 0.5 - uReveal.xy) / max(uReveal.z, 1.0);
    if (r >= 1.0) return false;
    float amount = uReveal.w * (1.0 - smoothstep(0.6, 1.0, r));
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    ivec2 q = (pixel + ivec2(uOrigin)) & 3;
    return (m[q.y * 4 + q.x] + 0.5) / 16.0 < amount;
}
// Palette fx (§9.11, M8.6): render/quad_batcher.hpp's tables texture; uPaletteOn = 0 skips it.
uniform sampler2D uPaletteFx;
uniform int uPaletteOn;
uniform int uCycleCount[15];
uniform int uCycleStep[15];
ivec3 obskurCode(vec3 c) {
    return ivec3(floor(c * 255.0 + 0.5));
}
vec3 obskurPaletteFx(vec3 c) {
    if (vPalette == 0u || uPaletteOn == 0) return c;
    ivec3 code = obskurCode(c);
    int cycle = int(vPalette & 255u);
    if (cycle >= 1 && cycle <= 15) {
        int n = uCycleCount[cycle - 1];
        for (int i = 0; i < n; ++i) {
            if (obskurCode(texelFetch(uPaletteFx, ivec2(i, cycle - 1), 0).rgb) == code) {
                int k = (i + uCycleStep[cycle - 1]) % n;
                c = texelFetch(uPaletteFx, ivec2(k, cycle - 1), 0).rgb;
                code = obskurCode(c);
                break;
            }
        }
    }
    int swap = int((vPalette >> 8u) & 255u);
    if (swap >= 1) {
        int row = 14 + swap;
        for (int i = 0; i < 16; ++i) {
            vec4 from = texelFetch(uPaletteFx, ivec2(i, row), 0);
            if (from.a < 0.5) break;
            if (obskurCode(from.rgb) == code) return texelFetch(uPaletteFx, ivec2(16 + i, row), 0).rgb;
        }
    }
    return c;
}
// The G-buffer (§9.6): albedo with the material id in alpha, the encoded normal with specular
// strength, emissive with flags. Normal and emissive maps arrive with M5.2.
#ifdef TRANSLUCENT
#include "render/srgb.glsl"
flat in vec3 vLight;
// The composited colour C (linear), premultiplied.
layout(location = 0) out vec4 oColor;
#else
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oNormal;
layout(location = 2) out vec4 oEmissive;
#endif
#ifdef REFLECTION
// Reflections (§11, M8.5): drawn onto C where the G-buffer holds water (material id 1). Each
// pixel finds the water's height from the depth, mirrors the sprite about it and fetches the
// sprite row that lands there, shifted sideways by the ripple of its world row.
flat in int vPad;
uniform sampler2D uSceneAlbedo;
uniform sampler2D uSceneDepth;
uniform float uReflectStrength;
uniform float uReflectFade;
uniform float uReflectDepth;
uniform float uReflectTint;
uniform vec3 uWaterColor; // linear
uniform vec3 uRipple;     // amplitude in pixels, rows per wave, phase in turns
void main() {
    ivec2 frag = ivec2(gl_FragCoord.xy);
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    if (abs(texelFetch(uSceneAlbedo, frag, 0).a * 255.0 - 1.0) > 0.5) discard;
    float depth = texelFetch(uSceneDepth, frag, 0).r;
    float waterZ = obskurReconstructWorld(pixel, depth, uOrigin, uRange).z;
    float below = vPlane.x - waterZ;
    if (below < -0.5 || below > uReflectDepth + 0.5) discard;
    int d = int(floor(2.0 * max(below, 0.0) + 0.5));
    int footRow = int(vPlane.y);
    int k = pixel.y - (footRow + d); // rows below the mirrored foot, from 1
    if (k < 1) discard;
    float row = float(pixel.y) + uOrigin.y; // world-anchored, so the waves stay on the water
    float wave = sin(6.28318530718 * (row / max(uRipple.y, 1.0) + uRipple.z));
    int shift = int(floor(uRipple.x * wave + 0.5));
    ivec2 size = vUv.zw;
    // Sprite row r lands on row 2·footRow + 1 + d − r.
    ivec2 p = ivec2(pixel.x - shift - (vRect.x + vPad), 2 * footRow + 1 + d - pixel.y - int(vPlane.z));
    if (p.x < 0 || p.x >= size.x || p.y < 0 || p.y >= size.y) discard;
    if (vPageFlip.y != 0) p.x = size.x - 1 - p.x;
    vec4 texel = texelFetch(uPages, ivec3(vUv.xy + p, vPageFlip.x), 0);
    texel = vec4(obskurPaletteFx(texel.rgb), texel.a) * vTint;
    if (texel.a < 0.5) discard;
    vec3 c = mix(obskurSrgbDecode(texel.rgb), uWaterColor, uReflectTint) * vLight;
    float t = clamp(float(k - 1) / float(size.y), 0.0, 1.0);
    float a = clamp(uReflectStrength * (1.0 - uReflectFade * t), 0.0, 1.0);
    a = floor(a * 8.0 + 0.5) / 8.0; // in steps, like the rest of the light
    if (a <= 0.0) discard;
    oColor = vec4(c * a, a);
}
#else
void main() {
    ivec2 pixel = ivec2(int(gl_FragCoord.x), uTarget.y - 1 - int(gl_FragCoord.y));
    ivec2 size = vUv.zw;
    ivec2 p;
    if (vSwayed != 0) {
        // Wind sway (§11, M8.2): the rect is padded on both sides; each row shifts by a whole
        // number of pixels, none at the bottom row, the full lean at the top.
        p = pixel - vRect.xy;
        p.x -= (vRect.z - size.x) / 2;
        float h = size.y > 1 ? float(size.y - 1 - p.y) / float(size.y - 1) : 0.0;
        p.x -= int(floor(vSway * h * h + 0.5));
        if (p.x < 0 || p.x >= size.x) discard;
    } else {
        p = (pixel - vRect.xy) % size;
    }
    if (vPageFlip.y != 0) p.x = size.x - 1 - p.x;
    if (vPageFlip.z != 0) p.y = size.y - 1 - p.y;
    // Animated tiles keep their frames side by side in the atlas (§10.4).
    if (vAnim.x > 1) p.x += ((uTimeMs / max(vAnim.y, 1)) % vAnim.x) * size.x;
    vec4 texel = texelFetch(uPages, ivec3(vUv.xy + p, vPageFlip.x), 0);
    texel.rgb = obskurPaletteFx(texel.rgb);
    float n = obskurPlaneNearness(vPlane, obskurPixelCentre(pixel, uOrigin));
#ifdef TRANSLUCENT
    vec4 c = texel * vTint;
    if (c.a < 0.5 / 255.0) discard;
    gl_FragDepth = clamp(obskurDepthFromNearness(n, uRange), 0.0, 1.0);
    vec4 emissive = (uMaps & 2) != 0 ? texelFetch(uEmissive, ivec3(vUv.xy + p, vPageFlip.x), 0)
                                     : vec4(0.0);
    vec3 linear = vUnlit != 0 ? obskurSrgbDecode(c.rgb)
                              : obskurSrgbDecode(c.rgb) * vLight + obskurSrgbDecode(emissive.rgb);
    if (vFlash != 0) linear = mix(linear, vec3(1.0), uFlashIntensity);
    oColor = vec4(linear * c.a, c.a);
#else
    if (texel.a < 0.5) discard; // binary alpha (§9.6): assets::isOpaque
    if (obskurRevealed(pixel, n)) discard; // screen-door reveal (M8.7)
    float materialId = vWater != 0 ? 1.0 / 255.0 : 0.0; // A's alpha: 0 default, 1 water (M8.5)
    oColor = vec4((texel * vTint).rgb, materialId);
    ivec3 at = ivec3(vUv.xy + p, vPageFlip.x);
    mat3 basis = obskurSurfaceBasis(vPlane);
    vec3 normal = obskurDefaultNormal(basis);
    vec4 material = (uMaps & 1) != 0 ? texelFetch(uMaterials, at, 0) : vec4(0.0, 0.0, 0.0, 0.5);
    if (material.rgb != vec3(0.0)) {
        vec3 t = material.rgb * 2.0 - 1.0;
        if (vPageFlip.y != 0) t.x = -t.x; // mirrored texels mirror the normal
        if (vPageFlip.z != 0) t.y = -t.y;
        normal = normalize(basis * t);
    }
    vec4 emissive = (uMaps & 2) != 0 ? texelFetch(uEmissive, at, 0) : vec4(0.0);
    // Round explicitly to the same byte as the CPU, including the zero components.
    vec3 encoded = floor((normal * 0.5 + 0.5) * 255.0 + 0.5) / 255.0;
    oNormal = vec4(encoded, emissive.a);
    // Alpha: the emissive strength for bloom (M7.6), 0–8 in steps of 1/32.
    if (vUnlit != 0) {
        emissive.rgb = (texel * vTint).rgb; // its own light (M8.1)
        oColor.rgb = vec3(0.0);
    }
    if (vFlash != 0) {
        emissive.rgb = mix(emissive.rgb, vec3(1.0), uFlashIntensity);
        oColor.rgb *= 1.0 - uFlashIntensity;
    }
    oEmissive = vec4(emissive.rgb, clamp(vGlow / 8.0, 0.0, 1.0));
#ifdef DEPTH_OFFSET
    // Δ moves the texel toward the camera: nearness grows by 2Δ (§4.6).
    float offset = floor(material.a * 255.0 + 0.5);
    n += 2.0 * (offset - 128.0);
#endif
    gl_FragDepth = clamp(obskurDepthFromNearness(n, uRange), 0.0, 1.0);
#endif
}
#endif
)"},
};

constexpr std::uint32_t kStride = sizeof(QuadInstance);
constexpr std::size_t kMinCapacity = 1024;

// One attribute per QuadInstance field the shaders read, all per instance (divisor 1). The rest
// (material and map bits) join as the passes that use them arrive. GL 3.3 has no base-instance
// draws, so a batch that starts later in the buffer moves the pointers.
void pointQuadAttributes(gfx::VertexArray& vao, const gfx::Buffer& buffer,
                         std::size_t firstInstance) {
    using gfx::AttribType;
    const std::size_t base = firstInstance * kStride;
    const auto attrib = [&](std::uint32_t location, int components, AttribType type,
                            std::size_t offset, bool integer) {
        vao.setAttribute(buffer, {.location = location,
                                  .components = components,
                                  .type = type,
                                  .normalized = !integer,
                                  .integer = integer,
                                  .stride = kStride,
                                  .offset = base + offset,
                                  .divisor = 1});
    };
    attrib(0, 4, AttribType::I16, offsetof(QuadInstance, rect), true);
    attrib(1, 4, AttribType::U16, offsetof(QuadInstance, uv), true);
    attrib(2, 2, AttribType::U16, offsetof(QuadInstance, page), true);
    attrib(3, 3, AttribType::F32, offsetof(QuadInstance, plane), false);
    attrib(4, 4, AttribType::U8, offsetof(QuadInstance, tint), false);
    attrib(5, 2, AttribType::U16, offsetof(QuadInstance, animMs), true);
    attrib(6, 1, AttribType::U32, offsetof(QuadInstance, flags), true);
    attrib(7, 1, AttribType::U32, offsetof(QuadInstance, palette), true);
}

} // namespace

std::optional<std::string> QuadBatcher::builtinShader(std::string_view path) {
    if (path == kProjectionGlslPath) return std::string(kProjectionGlsl);
    const auto it = kShaders.find(path);
    if (it == kShaders.end()) return GBuffer::builtinShader(path); // render/srgb.glsl
    return std::string(it->second);
}

bool QuadBatcher::reloadShaders(const gfx::ShaderLoader& override, std::string* error) {
    const gfx::ShaderLoader load = [&](std::string_view path) -> std::optional<std::string> {
        if (override) {
            if (auto text = override(path)) return text;
        }
        return builtinShader(path);
    };
    std::vector<std::string> files;
    const auto build = [&](std::vector<gfx::ShaderDefine> defines,
                           std::string_view label) -> std::optional<gfx::Program> {
        auto vs = gfx::preprocessShader("render/quad.vert", load,
                                        {.stage = gfx::ShaderStage::Vertex, .defines = defines});
        auto fs = gfx::preprocessShader("render/quad.frag", load,
                                        {.stage = gfx::ShaderStage::Fragment, .defines = defines});
        if (!vs.ok() || !fs.ok()) {
            *error = vs.ok() ? fs.error : vs.error;
            return std::nullopt;
        }
        for (const auto* s : {&*vs.shader, &*fs.shader}) {
            for (const std::string& f : s->files) {
                if (!f.empty() && std::find(files.begin(), files.end(), f) == files.end()) {
                    files.push_back(f);
                }
            }
        }
        return gfx::Program::build(label, *vs.shader, *fs.shader, error);
    };
    auto basic = build({}, "quad batcher");
    if (!basic) return false;
    auto offset = build({{"DEPTH_OFFSET", ""}}, "quad batcher depth offset");
    if (!offset) return false;
    auto translucent = build({{"TRANSLUCENT", ""}}, "quad batcher translucent");
    if (!translucent) return false;
    auto reflection = build({{"TRANSLUCENT", ""}, {"REFLECTION", ""}}, "quad batcher reflection");
    if (!reflection) return false;
    programs_[0] = std::move(*basic);
    programs_[1] = std::move(*offset);
    translucent_ = std::move(*translucent);
    reflection_ = std::move(*reflection);
    for (const gfx::Program* p : {&programs_[0], &programs_[1], &translucent_, &reflection_}) {
        p->setSampler("uPages", 0);
        p->setSampler("uMaterials", 1);
        p->setSampler("uEmissive", 2);
        p->setInt("uMaps", 0);
    }
    for (const gfx::Program* p : {&translucent_, &reflection_}) {
        p->setUniformBlock("Lights", 0);
        p->setInt("uLit", 0);
        p->setInt("uLightCount", 0);
    }
    for (const gfx::Program* p : {&programs_[0], &programs_[1], &translucent_, &reflection_}) {
        p->setSampler("uPaletteFx", 5);
        p->setInt("uPaletteOn", 0);
        p->setInt("uRevealOn", 0);
    }
    reflection_.setSampler("uSceneAlbedo", 3);
    reflection_.setSampler("uSceneDepth", 4);
    shaderFiles_ = std::move(files);
    return true;
}

std::unique_ptr<QuadBatcher> QuadBatcher::create(std::string* error) {
    auto batcher = std::unique_ptr<QuadBatcher>(new QuadBatcher());
    if (!batcher->reloadShaders({}, error)) return nullptr;
    batcher->instances_ = gfx::Buffer::create(kMinCapacity * kStride, nullptr,
                                              gfx::BufferUsage::Stream, "quad instances");
    batcher->stats_.capacity = kMinCapacity;
    batcher->vao_ = gfx::VertexArray::create("quad batcher");

    batcher->pointAttributes(0);
    return batcher;
}

void QuadBatcher::pointAttributes(std::size_t firstInstance) {
    pointQuadAttributes(vao_, instances_, firstInstance);
    attributeBase_ = firstInstance;
}

void QuadBatcher::setView(const QuadView& view) {
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setScissor(std::nullopt);
    gfx::state::setDepthTest(true);
    gfx::state::setDepthFunc(gfx::DepthFunc::LessEqual);
    for (const gfx::Program* p : {&programs_[0], &programs_[1], &translucent_, &reflection_}) {
        p->setIVec2("uTarget", view.target);
        p->setVec2("uOrigin", glm::vec2(view.origin));
        p->setVec2("uRange", {view.depth.nMin, view.depth.nMax});
        p->setInt("uTimeMs", view.timeMs);
        p->setFloat("uFlashIntensity", view.flashIntensity);
        const QuadWind calm{};
        const QuadWind& w = view.wind != nullptr ? *view.wind : calm;
        p->setVec2("uWind", w.wind);
        p->setVec4("uGust", {w.gust, w.turns, w.scale, w.swayPer});
        p->setInt("uBenderCount", w.benderCount);
        static const std::array<std::string, kMaxBenders> names = [] {
            std::array<std::string, kMaxBenders> n;
            for (int i = 0; i < kMaxBenders; ++i)
                n[std::size_t(i)] = "uBenders[" + std::to_string(i) + "]";
            return n;
        }();
        for (int i = 0; i < std::min(w.benderCount, kMaxBenders); ++i) {
            p->setVec4(names[std::size_t(i)], w.benders[std::size_t(i)]);
        }
        p->setInt("uRevealOn", view.reveal != nullptr ? 1 : 0);
        if (view.reveal != nullptr) {
            const QuadReveal& r = *view.reveal;
            p->setVec4("uReveal", {r.centre, r.radius, r.strength});
            p->setFloat("uRevealNearness", r.nearness);
        }
        const bool palette =
            view.palette != nullptr && view.palette->tables != nullptr && *view.palette->tables;
        p->setInt("uPaletteOn", palette ? 1 : 0);
        if (palette) {
            static const std::array<std::pair<std::string, std::string>, 15> tables = [] {
                std::array<std::pair<std::string, std::string>, 15> n;
                for (int i = 0; i < 15; ++i) {
                    n[std::size_t(i)] = {"uCycleCount[" + std::to_string(i) + "]",
                                         "uCycleStep[" + std::to_string(i) + "]"};
                }
                return n;
            }();
            for (std::size_t i = 0; i < tables.size(); ++i) {
                p->setInt(tables[i].first, view.palette->counts[i]);
                p->setInt(tables[i].second, view.palette->steps[i]);
            }
        }
    }
    if (view.palette != nullptr && view.palette->tables != nullptr && *view.palette->tables) {
        view.palette->tables->bind(5);
    }
}

StaticQuads QuadBatcher::createStatic(std::span<const QuadInstance> quads, glm::ivec2 anchor,
                                      std::string_view label) {
    StaticQuads s;
    s.count = quads.size();
    s.anchor = anchor;
    if (quads.empty()) return s;
    s.buffer = gfx::Buffer::create(quads, gfx::BufferUsage::Static, label);
    s.vao = gfx::VertexArray::create(label);
    pointQuadAttributes(s.vao, s.buffer, 0);
    return s;
}

void QuadBatcher::bindMaps(const gfx::Program& program, const gfx::TextureArray* materials,
                           const gfx::TextureArray* emissive) {
    int maps = 0;
    if (materials != nullptr && *materials) {
        materials->bind(1);
        maps |= 1;
    }
    if (emissive != nullptr && *emissive) {
        emissive->bind(2);
        maps |= 2;
    }
    program.setInt("uMaps", maps);
}

void QuadBatcher::drawStatic(const StaticQuads& quads, const gfx::TextureArray& pages,
                             const QuadView& view, const gfx::TextureArray* materials,
                             const gfx::TextureArray* emissive) {
    if (quads.count == 0 || !pages) return;
    setView(view);
    gfx::state::setDepthWrite(true);
    const gfx::Program& program = programs_[0];
    program.setIVec2("uOffset", quads.anchor - view.origin);
    pages.bind(0);
    bindMaps(program, materials, emissive);
    program.bind();
    gfx::draw(quads.vao, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(quads.count));
}

void QuadBatcher::reserve(std::size_t instances) {
    if (instances <= stats_.capacity) return;
    stats_.capacity = std::bit_ceil(instances);
    ++stats_.growths;
}

void QuadBatcher::draw(const RenderList& list, std::span<const gfx::TextureArray* const> textures,
                       const QuadView& view, std::span<const gfx::TextureArray* const> materials,
                       std::span<const gfx::TextureArray* const> emissive) {
    stats_.quads = 0;
    stats_.batches = 0;
    translucentCount_ = 0;
    reflectionCount_ = 0;
    if (list.empty()) return;

    // Orphan the storage, then write: the driver hands out fresh memory instead of waiting for
    // last frame's draws. The size only ever grows, so steady frames reuse the same allocation.
    // Opaque quads come first, then the overlay.
    // Opaque quads come first, then the overlay, then the translucent quads for
    // drawTranslucent().
    const std::span<const QuadInstance> opaque = list.quads(Layer::Opaque);
    const std::span<const QuadInstance> overlay = list.quads(Layer::Overlay);
    const std::span<const QuadInstance> translucent = list.quads(Layer::Translucent);
    const std::span<const QuadInstance> reflection = list.quads(Layer::Reflection);
    reserve(list.size());
    instances_.reallocate(stats_.capacity * kStride, nullptr);
    std::size_t offset = 0;
    for (const std::span<const QuadInstance> layer : {opaque, overlay, translucent, reflection}) {
        if (!layer.empty()) instances_.upload(offset, layer.data(), layer.size_bytes());
        offset += layer.size_bytes();
    }
    translucentBase_ = opaque.size() + overlay.size();
    translucentCount_ = translucent.size();
    reflectionBase_ = translucentBase_ + translucent.size();
    reflectionCount_ = reflection.size();

    setView(view);
    gfx::state::setDepthWrite(true);
    drawLayer(list, Layer::Opaque, 0, textures, materials, emissive, nullptr);
    // The overlay tests depth but does not write it (§4.6).
    gfx::state::setDepthWrite(false);
    drawLayer(list, Layer::Overlay, opaque.size(), textures, materials, emissive, nullptr);
    gfx::state::setDepthWrite(true);
}

void QuadBatcher::drawLayer(const RenderList& list, Layer layer, std::size_t base,
                            std::span<const gfx::TextureArray* const> textures,
                            std::span<const gfx::TextureArray* const> materials,
                            std::span<const gfx::TextureArray* const> emissive,
                            const gfx::Program* only) {
    for (const gfx::Program* p : {&programs_[0], &programs_[1], &translucent_, &reflection_}) {
        p->setIVec2("uOffset", {0, 0});
    }
    for (const QuadBatch& batch : list.batches(layer)) {
        if (batch.texture >= textures.size()) continue;
        const gfx::TextureArray* pages = textures[batch.texture];
        if (pages == nullptr || !*pages) continue;
        const std::size_t first = base + batch.first;
        if (first != attributeBase_) pointAttributes(first);
        pages->bind(0);
        // Depth-offset quads need their material array; without one they draw flat.
        const gfx::TextureArray* material =
            batch.texture < materials.size() ? materials[batch.texture] : nullptr;
        const bool offset =
            batch.pipeline == QuadPipeline::DepthOffset && material != nullptr && *material;
        const gfx::Program& program = only != nullptr ? *only : programs_[offset ? 1 : 0];
        bindMaps(program, material,
                 batch.texture < emissive.size() ? emissive[batch.texture] : nullptr);
        program.bind();
        gfx::draw(vao_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(batch.count));
        stats_.quads += batch.count;
        ++stats_.batches;
    }
}

void QuadBatcher::drawTranslucent(const RenderList& list,
                                  std::span<const gfx::TextureArray* const> textures,
                                  const QuadView& view, const TranslucentLight& light,
                                  std::span<const gfx::TextureArray* const> emissive) {
    stats_.translucentQuads = 0;
    if (translucentCount_ == 0 || list.quads(Layer::Translucent).size() != translucentCount_) {
        return;
    }
    setView(view);
    translucent_.setInt("uLit", light.lit ? 1 : 0);
    translucent_.setInt("uLightCount", static_cast<int>(std::min(light.lightCount, kMaxLights)));
    translucent_.setVec3("uSky", light.scene.sky);
    translucent_.setVec3("uGround", light.scene.ground);
    translucent_.setVec3("uSunDirection", light.scene.sunDirection);
    translucent_.setVec3("uSun", light.scene.sun);
    translucent_.setFloat("uWrap", light.scene.wrap);
    if (light.lightBuffer != 0) gfx::state::bindUniformBuffer(0, light.lightBuffer);
    gfx::state::setDepthTest(true);
    gfx::state::setDepthFunc(gfx::DepthFunc::LessEqual);
    gfx::state::setDepthWrite(false);
    gfx::state::setBlend(gfx::BlendMode::Premultiplied);
    const std::size_t quads = stats_.quads;
    const std::size_t batches = stats_.batches;
    drawLayer(list, Layer::Translucent, translucentBase_, textures, {}, emissive, &translucent_);
    stats_.translucentQuads = stats_.quads - quads;
    stats_.quads = quads;
    stats_.batches = batches;
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthWrite(true);
}

void QuadBatcher::drawReflections(const RenderList& list,
                                  std::span<const gfx::TextureArray* const> textures,
                                  const QuadView& view, const TranslucentLight& light,
                                  const ReflectionDesc& desc) {
    stats_.reflectionQuads = 0;
    if (reflectionCount_ == 0 || list.quads(Layer::Reflection).size() != reflectionCount_ ||
        desc.albedo == nullptr || desc.depthTexture == nullptr) {
        return;
    }
    setView(view);
    const gfx::Program& p = reflection_;
    p.setInt("uLit", light.lit ? 1 : 0);
    p.setInt("uLightCount", static_cast<int>(std::min(light.lightCount, kMaxLights)));
    p.setVec3("uSky", light.scene.sky);
    p.setVec3("uGround", light.scene.ground);
    p.setVec3("uSunDirection", light.scene.sunDirection);
    p.setVec3("uSun", light.scene.sun);
    p.setFloat("uWrap", light.scene.wrap);
    p.setFloat("uReflectStrength", desc.strength);
    p.setFloat("uReflectFade", desc.fade);
    p.setFloat("uReflectDepth", desc.depth);
    p.setFloat("uReflectTint", desc.tint);
    p.setVec3("uWaterColor", desc.waterColor);
    p.setVec3("uRipple", desc.ripple);
    if (light.lightBuffer != 0) gfx::state::bindUniformBuffer(0, light.lightBuffer);
    desc.albedo->bind(3);
    desc.depthTexture->bind(4);
    // Masked by the G-buffer's water, not by the depth test (the water is what is in front).
    gfx::state::setDepthTest(false);
    gfx::state::setDepthWrite(false);
    gfx::state::setBlend(gfx::BlendMode::Premultiplied);
    const std::size_t quads = stats_.quads;
    const std::size_t batches = stats_.batches;
    drawLayer(list, Layer::Reflection, reflectionBase_, textures, {}, {}, &reflection_);
    stats_.reflectionQuads = stats_.quads - quads;
    stats_.quads = quads;
    stats_.batches = batches;
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(true);
    gfx::state::setDepthWrite(true);
}

} // namespace obskur::render
