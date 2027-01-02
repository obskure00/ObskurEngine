#include "render/gbuffer.hpp"

#include "core/projection.hpp"
#include "core/projection_glsl.hpp"
#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"

#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <map>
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
    // Wet ground (§9.10, M8.4): surfaces facing up darken with uWetness and glint with banded
    // Blinn specular toward the camera (the view ray runs along (1, 1, 1)). A water film reflects
    // the light's own colour, so the glint is divided by the (darkened) albedo that the composite
    // multiplies the light by. Needs render/srgb.glsl.
    {"render/wet.glsl", R"(
uniform float uWetness;     // 0: dry
uniform float uWetSpecular; // the glint's strength at full wetness
float obskurWet(vec3 n) {
    return uWetness * smoothstep(0.5, 0.9, n.z);
}
// Water (material id 1 in A's alpha, M8.5) is always wet but not darkened.
bool obskurIsWater(float materialAlpha) {
    return abs(materialAlpha * 255.0 - 1.0) < 0.5;
}
float obskurWetDarken(float wet) {
    return 1.0 - 0.4 * wet;
}
vec3 obskurWetGlint(vec3 n, vec3 l, vec3 colour, float wet, vec4 albedoTexel) {
    if (wet <= 0.0 || uWetSpecular <= 0.0) return vec3(0.0);
    vec3 h = normalize(l + vec3(0.57735027));
    // Open water is a smoother mirror than a wet floor: a tighter highlight.
    float power = obskurIsWater(albedoTexel.a) ? 160.0 : 24.0;
    float s = uWetSpecular * wet * pow(max(dot(n, h), 0.0), power);
    s = floor(s * 3.0 + 0.5) / 3.0;
    if (s <= 0.0) return vec3(0.0);
    vec3 albedo = obskurSrgbDecode(albedoTexel.rgb);
    if (!obskurIsWater(albedoTexel.a)) albedo *= obskurWetDarken(wet);
    return colour * s / max(albedo, vec3(0.02));
}
)"},
    // Water's rippling normal (§11): a height from two drifting octaves of world-anchored noise,
    // sampled per whole world unit so the glints stay crisp pixels; its slope tilts the normal
    // by up to uWaterGlint. Needs render/noise.glsl.
    {"render/water.glsl", R"(
uniform float uWaterGlint; // 0: a flat mirror
uniform float uWaterTime;  // seconds
float obskurWaterHeight(vec2 q) {
    vec2 a = q / vec2(3.0, 6.0) + vec2(0.0, uWaterTime * 0.35);
    vec2 b = q / vec2(5.0, 3.0) - vec2(uWaterTime * 0.2, uWaterTime * 0.12);
    return obskurNoise(a) + 0.6 * obskurNoise(b);
}
vec3 obskurWaterNormal(vec3 p) {
    if (uWaterGlint <= 0.0) return vec3(0.0, 0.0, 1.0);
    vec2 q = floor(p.xy);
    float h = obskurWaterHeight(q);
    float k = 6.0 * uWaterGlint;
    return normalize(vec3((h - obskurWaterHeight(q + vec2(1.0, 0.0))) * k,
                          (h - obskurWaterHeight(q + vec2(0.0, 1.0))) * k, 1.0));
}
)"},
    // Pass 3 (§9.7): hemisphere ambient and the sun from the G-buffer normal. Point lights,
    // shadows and banding join here later.
    {"render/lighting.frag", R"(
#include "core/projection.glsl"
#include "render/noise.glsl"
#include "render/srgb.glsl"
#include "render/wet.glsl"
#include "render/water.glsl"
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;
uniform sampler2D uShadow; // S.g: the sun's share that reaches the pixel (§9.8)
uniform sampler2D uDepth;
uniform vec3 uSky;
uniform vec3 uGround;
uniform vec3 uSunDirection;
uniform vec3 uSun;
uniform float uWrap;
// Cloud shadows (§9.10, M7.4): the ray toward the sun meets the cloud layer at uCloudHeight,
// where the noise (cells of uCloudScale, drifted by uCloudOffset) covers uCloudCover of the
// sky; a covered ray loses uCloudStrength of the sun. Edges dither over uCloudSoftness.
uniform float uCloudCover; // 0: off
uniform float uCloudStrength;
uniform float uCloudHeight;
uniform float uCloudScale;
uniform float uCloudSoftness;
uniform vec2 uCloudOffset;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform int uWaterOn; // 1: the depth is bound for the water's normal and sky
uniform float uWaterSky;
layout(location = 0) out vec4 oLight;
float cloudShadow(ivec2 p) {
    if (uCloudCover <= 0.0 || uSunDirection.z < 0.05) return 1.0;
    float depth = texelFetch(uDepth, p, 0).r;
    if (depth >= 1.0) return 1.0;
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    vec3 w = obskurReconstructWorld(pixel, depth, uOrigin, uRange);
    vec2 q = w.xy + (uCloudHeight - w.z) * uSunDirection.xy / uSunDirection.z;
    float n = obskurFbm((q + uCloudOffset) / uCloudScale);
    float jitter = (obskurNoiseBayer4(pixel + ivec2(uOrigin)) - 0.5) * uCloudSoftness;
    return n + jitter > 1.0 - uCloudCover ? 1.0 - uCloudStrength : 1.0;
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 a = texelFetch(uAlbedo, p, 0);
    if (a.a > 0.999) { // unlit material
        oLight = vec4(1.0);
        return;
    }
    vec3 n = normalize(texelFetch(uNormal, p, 0).rgb * 2.0 - 1.0);
    vec3 light = mix(uGround, uSky, n.z * 0.5 + 0.5);
    if (obskurIsWater(a.a) && uWaterOn != 0) {
        // Water: a rippling normal for the glints, and a little of the sky mirrored over
        // the albedo.
        float depth = texelFetch(uDepth, p, 0).r;
        ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
        n = obskurWaterNormal(obskurReconstructWorld(pixel, depth, uOrigin, uRange));
        // Where a ripple tilts away from the view it mirrors the bright sky: a sparkle.
        float facing = max(dot(n, vec3(0.57735027)), 0.0);
        float sky = 0.4 + 2.0 * step(0.75, 1.0 - facing);
        light += uSky * uWaterSky * sky / max(obskurSrgbDecode(a.rgb), vec3(0.02));
    }
    float lambert = max((dot(n, uSunDirection) + uWrap) / (1.0 + uWrap), 0.0);
    float wet = obskurIsWater(a.a) ? 1.0 : obskurWet(n);
    float shade = texelFetch(uShadow, p, 0).g;
    if (shade > 0.0 && lambert > 0.0) shade *= cloudShadow(p);
    float sun = lambert * shade;
    if (sun > 0.0) light += obskurWetGlint(n, uSunDirection, uSun * shade, wet, a);
    oLight = vec4(light + uSun * sun, 1.0);
}
)"},
    // Value noise with period 256 cells from an integer hash, so it is the same on every GPU
    // (§9.10, M7.4), and the world-anchored 4×4 Bayer threshold the dithers share.
    {"render/noise.glsl", R"(
float obskurLattice(ivec2 c) {
    uvec2 q = uvec2(c & 255);
    uint h = q.x * 0x8da6b343u ^ q.y * 0xd8163841u ^ 0x9e3779b9u;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return float(h & 0xffffu) / 65535.0;
}
float obskurNoise(vec2 x) {
    vec2 i = floor(x);
    vec2 f = x - i;
    f = f * f * (3.0 - 2.0 * f);
    ivec2 c = ivec2(i);
    float a = mix(obskurLattice(c), obskurLattice(c + ivec2(1, 0)), f.x);
    float b = mix(obskurLattice(c + ivec2(0, 1)), obskurLattice(c + ivec2(1, 1)), f.x);
    return mix(a, b, f.y);
}
// Two octaves, 0–1; the second keeps the 256-cell period.
float obskurFbm(vec2 x) {
    return (2.0 * obskurNoise(x) + obskurNoise(x * 2.0 + vec2(17.0, 31.0))) / 3.0;
}
float obskurNoiseBayer4(ivec2 q) {
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    q &= 3;
    return (m[q.y * 4 + q.x] + 0.5) / 16.0;
}
)"},
    // Backdrop layers (§9.10, M7.5): one fullscreen triangle per layer at maximum depth, so the
    // depth test (less-or-equal, no writes) keeps it to the background.
    {"render/backdrop.vert", R"(
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 1.0, 1.0);
}
)"},
    {"render/backdrop.frag", R"(
uniform sampler2DArray uPages;
uniform ivec2 uTarget;
uniform ivec2 uPos; // the image's top-left, target pixels, y down
uniform ivec2 uUv;
uniform ivec2 uSize;
uniform int uPage;
uniform ivec2 uRepeat;
uniform vec4 uTint;
layout(location = 0) out vec4 oAlbedo;
layout(location = 1) out vec4 oNormal;
layout(location = 2) out vec4 oEmissive;
int wrap(int v, int n) {
    int m = v % n;
    return m < 0 ? m + n : m;
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.x, uTarget.y - 1 - int(gl_FragCoord.y)) - uPos;
    if (uRepeat.x != 0) p.x = wrap(p.x, uSize.x);
    if (uRepeat.y != 0) p.y = wrap(p.y, uSize.y);
    if (p.x < 0 || p.y < 0 || p.x >= uSize.x || p.y >= uSize.y) discard;
    vec4 t = texelFetch(uPages, ivec3(uUv + p, uPage), 0);
    if (t.a < 0.5) discard;
    oAlbedo = vec4(t.rgb * uTint.rgb, 1.0); // unlit: the background as drawn
    oNormal = vec4(128.0 / 255.0, 128.0 / 255.0, 1.0, 0.0);
    oEmissive = vec4(0.0);
}
)"},
    // Light shafts (§9.10, M7.5): one quad per shaft over its screen bounds, added into C.
    {"render/shaft.vert", R"(
uniform ivec2 uTarget;
uniform vec4 uBounds; // x, y, w, h: target pixels, y down
void main() {
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = uBounds.xy + corner * uBounds.zw;
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
}
)"},
    {"render/shaft.frag", R"(
#include "core/projection.glsl"
#include "render/noise.glsl"
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform vec2 uFoot; // target pixels, y down
uniform float uPlane; // x + y of the foot: the shaft's vertical plane
uniform float uWidth;
uniform float uLength;
uniform float uSlant;
uniform float uNoise;
uniform int uBands;
uniform float uTime;
uniform vec3 uColor; // linear, scaled
layout(location = 0) out vec4 oColor;
void main() {
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    vec2 c = vec2(pixel) + 0.5;
    float up = uFoot.y - c.y;
    if (up < 0.0 || up > uLength) discard;
    float t = up / uLength; // 0 at the foot, 1 where it enters
    float across = (c.x - (uFoot.x + uSlant * up)) / (0.5 * uWidth);
    if (abs(across) >= 1.0) discard;
    float depth = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (depth < 1.0) {
        vec3 w = obskurReconstructWorld(pixel, depth, uOrigin, uRange);
        if (w.x + w.y > uPlane + 1.0) discard; // in front of the shaft
    }
    // Soft across, faded in at the foot and out where it enters, strongest high up.
    float a = (1.0 - across * across) * (0.3 + 0.7 * t) * smoothstep(0.0, 0.15, t) *
              smoothstep(1.0, 0.75, t);
    if (uNoise > 0.0) {
        float n = obskurFbm(vec2(across * 3.0 + uTime * 0.15, t * 0.8 - uTime * 0.05));
        a *= 1.0 - uNoise * n;
    }
    if (uBands > 0) {
        float bands = float(uBands);
        float b = obskurNoiseBayer4(pixel + ivec2(uOrigin)) - 0.5;
        a = clamp(floor(a * bands + b + 0.5) / bands, 0.0, 1.0);
    }
    if (a <= 0.0) discard;
    oColor = vec4(uColor * a, 1.0);
}
)"},
    // Pixel bloom (§9.5 pass 8, §9.11, M7.6). uMode 0: the source, decode(E) × strength above
    // the threshold, averaged 2×2 into half size; 1: a 2×2 average down; 2: the level below,
    // upsampled bilinearly, plus this level; 3: the half-size result upsampled to full size,
    // banded in perceived brightness with the world-anchored Bayer dither and added into C.
    // Bilinear taps come from texelFetch, so results match on every GPU.
    {"render/bloom.frag", R"(
#include "render/srgb.glsl"
#include "render/noise.glsl"
uniform int uMode;
uniform sampler2D uSource; // E (mode 0), the level above (1), this level (2)
uniform sampler2D uLower; // the smaller level (2, 3)
uniform float uThreshold;
uniform float uIntensity;
uniform float uSpread;
uniform float uBloomCap;
uniform int uBands;
uniform ivec2 uOrigin;
uniform ivec2 uTarget;
layout(location = 0) out vec4 oColor;
vec3 emissive(ivec2 p) {
    ivec2 size = textureSize(uSource, 0);
    if (p.x >= size.x || p.y >= size.y) return vec3(0.0);
    vec4 e = texelFetch(uSource, p, 0);
    vec3 c = obskurSrgbDecode(e.rgb) * e.a * 8.0;
    float l = max(max(c.r, c.g), c.b);
    return l > uThreshold ? c * ((l - uThreshold) / l) : vec3(0.0);
}
vec3 fetchClamped(sampler2D t, ivec2 p) {
    return texelFetch(t, clamp(p, ivec2(0), textureSize(t, 0) - 1), 0).rgb;
}
// The smaller level at this level's pixel p (half the size): bilinear between its texels.
vec3 upsample(ivec2 p) {
    vec2 f = (vec2(p) + 0.5) * 0.5 - 0.5;
    ivec2 i = ivec2(floor(f));
    vec2 w = f - vec2(i);
    vec3 a = mix(fetchClamped(uLower, i), fetchClamped(uLower, i + ivec2(1, 0)), w.x);
    vec3 b = mix(fetchClamped(uLower, i + ivec2(0, 1)), fetchClamped(uLower, i + ivec2(1, 1)), w.x);
    return mix(a, b, w.y);
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (uMode == 0) {
        ivec2 q = p * 2;
        vec3 c = emissive(q) + emissive(q + ivec2(1, 0)) + emissive(q + ivec2(0, 1)) +
                 emissive(q + ivec2(1, 1));
        oColor = vec4(c * 0.25, 1.0);
    } else if (uMode == 1) {
        ivec2 q = p * 2;
        vec3 c = fetchClamped(uSource, q) + fetchClamped(uSource, q + ivec2(1, 0)) +
                 fetchClamped(uSource, q + ivec2(0, 1)) + fetchClamped(uSource, q + ivec2(1, 1));
        oColor = vec4(c * 0.25, 1.0);
    } else if (uMode == 2) {
        oColor = vec4(texelFetch(uSource, p, 0).rgb + uSpread * upsample(p), 1.0);
    } else {
        vec3 b = upsample(p) * uIntensity;
        float l = max(max(b.r, b.g), b.b);
        if (l <= 1e-5) discard;
        if (uBands > 0) {
            ivec2 world = ivec2(p.x, uTarget.y - 1 - p.y) + uOrigin;
            float n = float(uBands);
            float d = obskurNoiseBayer4(world) - 0.5;
            float q = max(floor(pow(l, 1.0 / 2.2) * n + d + 0.5), 0.0) / n;
            b *= pow(q, 2.2) / l;
        }
        // Limit the combined, quantised halo without changing its hue.
        float peak = max(max(b.r, b.g), b.b);
        if (peak > uBloomCap) b *= uBloomCap / peak;
        oColor = vec4(b, 1.0);
    }
}
)"},
    // Height fog (§9.10, M7.4), blended over C: the share of fog by how deep the surface lies
    // below uFogHeight, thinned by drifting noise, quantised to uFogBands steps with the
    // world-anchored Bayer dither.
    {"render/fog.frag", R"(
#include "core/projection.glsl"
#include "render/noise.glsl"
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform vec3 uFogColor; // linear, lit
uniform float uFogHeight;
uniform float uFogDensity;
uniform float uFogMax;
uniform float uFogCap;
uniform float uFogNoise;
uniform float uFogScale;
uniform vec2 uFogOffset;
uniform int uFogBands;
layout(location = 0) out vec4 oColor;
void main() {
    float depth = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (depth >= 1.0) discard; // the background
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    vec3 w = obskurReconstructWorld(pixel, depth, uOrigin, uRange);
    float below = uFogHeight - w.z;
    if (below <= 0.0) discard;
    float a = uFogMax * (1.0 - exp(-uFogDensity * below));
    if (uFogNoise > 0.0) a *= 1.0 - uFogNoise * obskurFbm((w.xy + uFogOffset) / uFogScale);
    if (uFogBands > 0) {
        float n = float(uFogBands);
        float b = obskurNoiseBayer4(pixel + ivec2(uOrigin)) - 0.5;
        a = clamp(floor(a * n + b + 0.5) / n, 0.0, 1.0);
    }
    if (a <= 0.0) discard;
    oColor = vec4(uFogColor, min(a, uFogCap));
}
)"},
    // Ray marching through the shadow heightfield (§9.8, roadmap M6.4): a point is blocked
    // where it lies inside its texel's span [−G, R]. bayer4 gives the world-anchored jitter.
    {"render/heightfield.glsl", R"(
uniform sampler2D uHeightfield;
uniform vec2 uHeightfieldOrigin; // world xy of texel (0, 0)
bool obskurOccluded(vec3 q) {
    ivec2 t = ivec2(floor((q.xy - uHeightfieldOrigin) / 2.0));
    ivec2 size = textureSize(uHeightfield, 0);
    if (t.x < 0 || t.y < 0 || t.x >= size.x || t.y >= size.y) return false;
    vec2 span = texelFetch(uHeightfield, t, 0).rg;
    return q.z <= span.x && q.z >= -span.y;
}
float obskurBayer4(ivec2 q) {
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    q &= 3;
    return (m[q.y * 4 + q.x] + 0.5) / 16.0;
}
)"},
    // Pass 3, point and spot lights (§9.7): one quad per light over its projected bounds.
    {"render/light.vert", R"(
#include "core/projection.glsl"
layout(std140) uniform Lights {
    vec4 uLights[512]; // per light: position, radius · colour · direction, cosOuter · cosInner, shadows, falloff
};
uniform ivec2 uTarget;
uniform vec2 uOrigin;
flat out int vLight;
void main() {
    vec4 pr = uLights[gl_InstanceID * 4];
    vec2 centre = obskurProject(pr.xyz) - uOrigin;
    vec2 halfSize = vec2(1.415, 1.225) * pr.w;
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = centre - halfSize + corner * 2.0 * halfSize;
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vLight = gl_InstanceID;
}
)"},
    // Rounding a depth24 value and reconstructing in float can put a flat floor a
    // few ulps either side of its height. Keep the correction along the projection
    // ray (1,1,1), and small even for deliberately very wide depth ranges.
    {"render/plane.glsl", R"(
vec3 obskurStablePlane(ivec2 pixel, float depth, vec2 origin, vec2 range) {
    vec2 s = obskurPixelCentre(pixel, origin);
    vec3 p = obskurWorldFromNearness(s, obskurNearnessFromDepth(depth, range));
    float z = round(p.z);
    float limit = min(1.0 / 1024.0, (range.y - range.x) * exp2(-22.0));
    if (abs(z - p.z) > limit) return p;
    // Rebuild x and y from the centre to avoid keeping the original rounding error.
    return vec3(s.y + z + 0.5 * s.x, s.y + z - 0.5 * s.x, z);
}
)"},
    {"render/light.frag", R"(
#include "core/projection.glsl"
#include "render/plane.glsl"
#include "render/heightfield.glsl"
#include "render/noise.glsl"
#include "render/srgb.glsl"
#include "render/wet.glsl"
#include "render/water.glsl"
uniform int uShadows; // 1: the heightfield is bound
layout(std140) uniform Lights {
    vec4 uLights[512];
};
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
flat in int vLight;
layout(location = 0) out vec4 oLight;
void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    vec4 albedo = texelFetch(uAlbedo, texel, 0);
    if (albedo.a > 0.999) discard; // unlit
    float depth = texelFetch(uDepth, texel, 0).r;
    vec3 p = obskurStablePlane(obskurPixel(gl_FragCoord.xy, uTarget.y), depth, uOrigin, uRange);
    vec4 pr = uLights[vLight * 4];
    vec3 colour = uLights[vLight * 4 + 1].rgb;
    vec4 spot = uLights[vLight * 4 + 2];
    float cosInner = uLights[vLight * 4 + 3].x;
    vec3 toLight = pr.xyz - p;
    float d = length(toLight);
    if (d >= pr.w) discard;
    vec3 l = toLight / max(d, 1e-4);
    // Windowed smooth falloff: 1 at the light, 0 at the radius.
    float x = d / pr.w;
    float window = clamp(1.0 - x * x * x * x, 0.0, 1.0);
    float attenuation = uLights[vLight * 4 + 3].z;
    float falloff = window * window / (1.0 + attenuation * x * x);
    if (spot.w > -1.0) falloff *= smoothstep(spot.w, cosInner, dot(-l, spot.xyz));
    if (uShadows != 0 && uLights[vLight * 4 + 3].y > 0.5) {
        // 16 jittered steps from the surface to the light; the first unit is skipped.
        float jitter = obskurBayer4(obskurPixel(gl_FragCoord.xy, uTarget.y) + ivec2(uOrigin));
        vec3 from = p + normalize(texelFetch(uNormal, texel, 0).rgb * 2.0 - 1.0) * 1.5;
        vec3 ray = pr.xyz - from;
        for (int i = 0; i < 16; ++i) {
            float t = (float(i) + jitter) / 16.0;
            if (t * d < 1.0) continue;
            if (obskurOccluded(from + ray * t)) discard;
        }
    }
    vec4 nTexel = texelFetch(uNormal, texel, 0);
    vec3 n = normalize(nTexel.rgb * 2.0 - 1.0);
    if (obskurIsWater(albedo.a)) n = obskurWaterNormal(p);
    float lambert = max(dot(n, l), 0.0);
    // Blinn specular toward the camera (the view ray runs along (1, 1, 1)), in three bands.
    vec3 h = normalize(l + vec3(0.57735027));
    float specular = nTexel.a * pow(max(dot(n, h), 0.0), 24.0);
    specular = floor(specular * 3.0 + 0.5) / 3.0;
    float wet = obskurIsWater(albedo.a) ? 1.0 : obskurWet(n);
    vec3 glint = lambert > 0.0 ? obskurWetGlint(n, l, colour * falloff, wet, albedo) : vec3(0.0);
    oLight = vec4(colour * falloff * (lambert + specular) + glint, 1.0);
}
)"},
    // Pass 3, light sprites (§9.7, roadmap M5.7): one textured quad per sprite.
    {"render/light_sprite.vert", R"(
layout(std140) uniform LightSprites {
    vec4 uSprites[512]; // per sprite: rect; uv, page, flip; colour; zMin, zMax
};
uniform ivec2 uTarget;
flat out int vSprite;
void main() {
    vec4 rect = uSprites[gl_InstanceID * 4];
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = rect.xy + corner * rect.zw;
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vSprite = gl_InstanceID;
}
)"},
    {"render/light_sprite.frag", R"(
#include "core/projection.glsl"
#include "render/srgb.glsl"
layout(std140) uniform LightSprites {
    vec4 uSprites[512];
};
uniform sampler2DArray uPages;
uniform sampler2D uAlbedo;
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
flat in int vSprite;
layout(location = 0) out vec4 oLight;
void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    vec4 albedo = texelFetch(uAlbedo, texel, 0);
    if (albedo.a > 0.999) discard; // unlit
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    ivec4 rect = ivec4(uSprites[vSprite * 4]);
    vec4 uv = uSprites[vSprite * 4 + 1];
    ivec2 p = pixel - rect.xy;
    if (uv.w > 0.5) p.x = rect.z - 1 - p.x;
    vec4 t = texelFetch(uPages, ivec3(ivec2(uv.xy) + p, int(uv.z)), 0);
    if (t.a <= 0.0) discard;
    vec2 span = uSprites[vSprite * 4 + 3].xy;
    float z = obskurReconstructWorld(pixel, texelFetch(uDepth, texel, 0).r, uOrigin, uRange).z;
    if (z < span.x || z > span.y) discard;
    oLight = vec4(obskurSrgbDecode(t.rgb) * t.a * uSprites[vSprite * 4 + 2].rgb, 1.0);
}
)"},
    // The buffer views of the render debug panel (§9.12). C holds linear colour and the resolve
    // encodes it, so each view decodes the code it wants to show.
    {"render/debug_view.frag", R"(
#include "core/projection.glsl"
#include "render/plane.glsl"
#include "render/srgb.glsl"
uniform sampler2D uAlbedo;
uniform sampler2D uNormal;
uniform sampler2D uEmissive;
uniform sampler2D uLight;
uniform sampler2D uDepth;
uniform sampler2D uHeightfield;
uniform int uView;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
layout(location = 0) out vec4 oColor;
vec3 hue(float t) {
    return clamp(abs(fract(t + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 code;
    if (uView == 7) {
        ivec2 size = textureSize(uHeightfield, 0);
        ivec2 t = ivec2(p.x, uTarget.y - 1 - p.y) + (size - uTarget) / 2;
        code = vec3(0.0);
        if (t.x >= 0 && t.y >= 0 && t.x < size.x && t.y < size.y) {
            vec2 span = texelFetch(uHeightfield, t, 0).rg; // top, −bottom
            if (span.x >= -span.y) {
                float band = floor(span.x / 8.0);
                code = hue(band * 0.13) * (0.55 + 0.45 * fract(band * 0.5 + 0.25));
                if (-span.y > -900.0) code = mix(code, vec3(1.0), 0.5); // floating
            }
        }
        oColor = vec4(obskurSrgbDecode(code), 1.0);
        return;
    }
    if (uView == 1) {
        code = texelFetch(uAlbedo, p, 0).rgb;
    } else if (uView == 2) {
        code = texelFetch(uNormal, p, 0).rgb;
    } else if (uView == 6) {
        code = texelFetch(uEmissive, p, 0).rgb;
    } else if (uView == 5) {
        oColor = vec4(clamp(texelFetch(uLight, p, 0).rgb, 0.0, 1.0), 1.0);
        return;
    } else {
        float depth = texelFetch(uDepth, p, 0).r;
        if (depth >= 1.0) {
            code = vec3(0.0);
        } else if (uView == 3) {
            code = vec3(1.0 - depth * 0.85);
        } else {
            vec3 w = obskurStablePlane(obskurPixel(gl_FragCoord.xy, uTarget.y), depth,
                                       uOrigin, uRange);
            float band = floor(w.z / 8.0);
            code = hue(band * 0.13) * (0.55 + 0.45 * fract(band * 0.5 + 0.25));
        }
    }
    oColor = vec4(obskurSrgbDecode(code), 1.0);
}
)"},
    // Blob shadows (§9.8, roadmap M6.1): one quad per blob over the disc's projected bounds.
    {"render/blob_shadow.vert", R"(
#include "core/projection.glsl"
layout(std140) uniform Blobs {
    vec4 uBlobs[512]; // per blob: centre, radius; strength
};
uniform ivec2 uTarget;
uniform vec2 uOrigin;
flat out int vBlob;
void main() {
    vec4 c = uBlobs[gl_InstanceID * 2];
    vec2 centre = obskurProject(c.xyz) - uOrigin;
    // A disc of radius r on flat ground spans ±r√2 across and ±r√2/2 down the screen.
    vec2 halfSize = vec2(1.415, 0.708) * c.w + 1.0;
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = centre - halfSize + corner * 2.0 * halfSize;
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vBlob = gl_InstanceID;
}
)"},
    {"render/blob_shadow.frag", R"(
#include "core/projection.glsl"
layout(std140) uniform Blobs {
    vec4 uBlobs[512];
};
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform int uSoft;
flat in int vBlob;
layout(location = 0) out vec4 oShadow;
void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uDepth, texel, 0).r;
    if (depth >= 1.0) discard; // the background
    vec4 c = uBlobs[vBlob * 2];
    vec2 s = obskurPixelCentre(obskurPixel(gl_FragCoord.xy, uTarget.y), uOrigin);
    // The disc's plane at this pixel, and the surface the pixel shows.
    float nDisc = obskurPlaneNearness(obskurFlatPlane(c.z), s);
    float nScene = obskurNearnessFromDepth(depth, uRange);
    // Not that ground: a sprite standing on it (its lowest row is 2 nearer), a wall, lower ground.
    if (abs(nScene - nDisc) > 1.5) discard;
    vec3 p = obskurWorldFromNearness(s, nDisc);
    float d = length(p.xy - c.xy) / c.w;
    if (d >= 1.0) discard;
    // Two steps: a dark core and a lighter rim.
    float weight = uSoft != 0 ? 1.0 - smoothstep(0.32, 1.0, d) : (d < 0.65 ? 1.0 : 0.55);
    float strength = uBlobs[vBlob * 2 + 1].x * weight;
    oShadow = vec4(1.0 - strength, 1.0, 1.0, 1.0); // S.r: ambient occlusion
}
)"},
    // Silhouette shadows (§9.8, roadmap M6.2): one quad per sprite over its shadow's bounds;
    // each ground pixel finds the sprite texel the sun projects onto it.
    {"render/silhouette.vert", R"(
layout(std140) uniform Silhouettes {
    vec4 uSilhouettes[640]; // per sprite: rect; foot, ground; pivot, size; uv, page, flip; strength
};
uniform ivec2 uTarget;
flat out int vSprite;
void main() {
    vec4 rect = uSilhouettes[gl_InstanceID * 5];
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vec2 p = rect.xy + corner * rect.zw;
    vec2 ndc = p / vec2(uTarget) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vSprite = gl_InstanceID;
}
)"},
    {"render/silhouette.frag", R"(
#include "core/projection.glsl"
layout(std140) uniform Silhouettes {
    vec4 uSilhouettes[640];
};
uniform sampler2DArray uPages;
uniform sampler2D uDepth;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform vec2 uK; // sun.xy / sun.z
flat in int vSprite;
layout(location = 0) out vec4 oShadow;
void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uDepth, texel, 0).r;
    if (depth >= 1.0) discard;
    vec4 footGround = uSilhouettes[vSprite * 5 + 1];
    vec4 pivotSize = uSilhouettes[vSprite * 5 + 2];
    vec4 uv = uSilhouettes[vSprite * 5 + 3];
    vec2 s = obskurPixelCentre(obskurPixel(gl_FragCoord.xy, uTarget.y), uOrigin);
    float nGround = obskurPlaneNearness(obskurFlatPlane(footGround.w), s);
    if (abs(obskurNearnessFromDepth(depth, uRange) - nGround) > 1.5) discard; // not that ground
    vec2 d = obskurWorldFromNearness(s, nGround).xy - footGround.xy;
    // A texel dx columns right of the foot and H above the ground falls at
    // foot + dx·(0.5, −0.5) − H·k: solve for dx and H.
    float det = -0.5 * (uK.x + uK.y);
    if (abs(det) < 1e-3) discard; // the sun along the sprite's plane: no area
    float dx = (uK.x * d.y - uK.y * d.x) / det;
    float h = 0.5 * (d.x + d.y) / det - (footGround.z - footGround.w);
    if (h < 0.0) discard;
    ivec2 t = ivec2(int(pivotSize.x) + int(floor(dx)), int(pivotSize.y) - int(floor(h)));
    ivec2 size = ivec2(pivotSize.zw);
    if (t.x < 0 || t.y < 0 || t.x >= size.x || t.y >= size.y) discard;
    if (uv.w > 0.5) t.x = size.x - 1 - t.x;
    if (texelFetch(uPages, ivec3(ivec2(uv.xy) + t, int(uv.z)), 0).a < 0.5) discard;
    oShadow = vec4(1.0, 1.0 - uSilhouettes[vSprite * 5 + 4].x, 1.0, 1.0);
}
)"},
    // Sun shadows (§9.8, roadmap M6.4): every pixel marches toward the sun.
    {"render/sun_shadow.frag", R"(
#include "core/projection.glsl"
#include "render/heightfield.glsl"
uniform sampler2D uDepth;
uniform sampler2D uNormal;
uniform ivec2 uTarget;
uniform vec2 uOrigin;
uniform vec2 uRange;
uniform vec3 uSun;
uniform int uSoft;
layout(location = 0) out vec4 oShadow;
float visibility(vec3 p, vec3 ray, float jitter) {
    for (int i = 0; i < 24; ++i) {
        vec3 q = p + ray * ((float(i) + jitter) * 4.0 + 1.0);
        if (obskurOccluded(q)) return 0.0;
    }
    return 1.0;
}
void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    float depth = texelFetch(uDepth, texel, 0).r;
    if (depth >= 1.0) discard;
    ivec2 pixel = obskurPixel(gl_FragCoord.xy, uTarget.y);
    // Start off the surface along its normal so that faces don't shadow themselves.
    vec3 n = normalize(texelFetch(uNormal, texel, 0).rgb * 2.0 - 1.0);
    if (dot(n, uSun) <= 0.0) discard; // facing away: the lighting's lambert already darkens it
    vec3 p = obskurReconstructWorld(pixel, depth, uOrigin, uRange) + n * 1.5;
    float jitter = obskurBayer4(pixel + ivec2(uOrigin));
    float light = visibility(p, uSun, jitter);
    if (uSoft != 0) {
        // A fixed five-point sun disc. Spread grows with blocker distance.
        // Keep the rays above the horizon and stable as the camera moves.
        float spread = min(0.095, uSun.z * 0.8);
        vec3 axis = abs(uSun.z) < 0.99 ? vec3(0,0,1) : vec3(0,1,0);
        vec3 right = normalize(cross(axis, uSun));
        vec3 up = cross(uSun, right);
        light += visibility(p, normalize(uSun + spread * right), jitter);
        light += visibility(p, normalize(uSun - spread * right), jitter);
        light += visibility(p, normalize(uSun + spread * up), jitter);
        light += visibility(p, normalize(uSun - spread * up), jitter);
        light *= 0.2;
    }
    if (light >= 1.0) discard;
    oShadow = vec4(1.0, light, 1.0, 1.0);
}
)"},
    // Pass 4 (§9.5): A × L + E in linear space. Banding (M5.5) and the shadow term S (M6) join
    // here later.
    {"render/composite.frag", R"(
#include "render/srgb.glsl"
uniform sampler2D uAlbedo;
uniform sampler2D uLight;
uniform sampler2D uEmissive;
uniform sampler2D uShadow; // S (§9.8): multiplies the light of lit texels
// Light banding (§9.7): intensity quantised to uBands bands (0: off) with an ordered Bayer
// offset of uDither bands, anchored to the projected world (uOrigin is the framebuffer's
// top-left corner in projected pixels), so the pattern scrolls with the world.
uniform int uBands;
uniform float uDither;
uniform ivec2 uOrigin;
uniform int uTargetHeight;
#include "render/wet.glsl"
uniform sampler2D uNormal; // wet ground (M8.4): surfaces facing up darken
layout(location = 0) out vec4 oColor;
float bayer4(ivec2 q) {
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    return (m[q.y * 4 + q.x] + 0.5) / 16.0;
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 a = texelFetch(uAlbedo, p, 0);
    vec3 albedo = obskurSrgbDecode(a.rgb);
    vec3 light = texelFetch(uLight, p, 0).rgb;
    vec3 emissive = obskurSrgbDecode(texelFetch(uEmissive, p, 0).rgb);
    if (a.a < 0.999) light *= texelFetch(uShadow, p, 0).r;
    if (uWetness > 0.0 && a.a < 0.999 && !obskurIsWater(a.a)) {
        vec3 n = normalize(texelFetch(uNormal, p, 0).rgb * 2.0 - 1.0);
        albedo *= obskurWetDarken(obskurWet(n));
    }
    if (uBands > 0 && a.a < 0.999) {
        float intensity = max(max(light.r, light.g), light.b);
        if (intensity > 1e-5) {
            ivec2 world = ivec2(p.x, uTargetHeight - 1 - p.y) + uOrigin;
            float b = bayer4(world & 3) - 0.5;
            // Bands are even steps of perceived brightness (intensity^(1/2.2)), so dim light
            // keeps as many steps as bright light.
            float n = float(uBands);
            float q = max(floor(pow(intensity, 1.0 / 2.2) * n + b * uDither + 0.5), 0.0) / n;
            light *= pow(q, 2.2) / intensity;
        }
    }
    oColor = vec4(albedo * light + emissive, 1.0);
}
)"},
    // Linear C to sRGB codes, rounded to the nearest of 256 so the unorm store is exact.
    {"render/resolve.frag", R"(
#include "render/srgb.glsl"
uniform sampler2D uColor;
// Grading (§9.11, M7.2): 0 none, 1 LUT A, 2 A mixed with B by uBlend. Exact trilinear
// interpolation from texelFetch, so an identity LUT returns the 8-bit colour unchanged.
uniform int uGrade;
uniform float uExposure;
uniform float uGradeStrength;
uniform sampler3D uGradeA;
uniform sampler3D uGradeB;
uniform float uBlend;
// Vignette (§9.11, M7.2): mixes toward uVignetteColor, banded and dithered on the world grid.
uniform float uVignette;
uniform vec3 uVignetteColor;
uniform float uVignetteInner;
uniform int uVignetteBands;
// Palette mode (§9.11, M7.1): the nearest-colour LUT, looked up after a world-anchored Bayer
// offset of ±uDither/2 sRGB codes, so every output pixel is a palette colour (invariant 4).
uniform int uPalette;
uniform sampler3D uLut;
uniform float uDither;
uniform ivec2 uOrigin;
uniform ivec2 uTarget;
layout(location = 0) out vec4 oColor;
float bayer4(ivec2 q) {
    const float m[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0,
                                  3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
    return (m[q.y * 4 + q.x] + 0.5) / 16.0;
}
vec3 grade(sampler3D lut, vec3 c) {
    int last = textureSize(lut, 0).x - 1;
    vec3 f = c * float(last);
    ivec3 i = min(ivec3(floor(f)), ivec3(last - 1));
    vec3 w = f - vec3(i);
    vec3 c00 = mix(texelFetch(lut, i, 0).rgb, texelFetch(lut, i + ivec3(1, 0, 0), 0).rgb, w.x);
    vec3 c10 = mix(texelFetch(lut, i + ivec3(0, 1, 0), 0).rgb,
                   texelFetch(lut, i + ivec3(1, 1, 0), 0).rgb, w.x);
    vec3 c01 = mix(texelFetch(lut, i + ivec3(0, 0, 1), 0).rgb,
                   texelFetch(lut, i + ivec3(1, 0, 1), 0).rgb, w.x);
    vec3 c11 = mix(texelFetch(lut, i + ivec3(0, 1, 1), 0).rgb,
                   texelFetch(lut, i + ivec3(1, 1, 1), 0).rgb, w.x);
    return mix(mix(c00, c10, w.y), mix(c01, c11, w.y), w.z);
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 c = floor(obskurSrgbEncode(texelFetch(uColor, p, 0).rgb * uExposure) * 255.0 + 0.5) / 255.0;
    ivec2 world = ivec2(p.x, uTarget.y - 1 - p.y) + uOrigin;
    float b = bayer4(world & 3) - 0.5;
    if (uGrade > 0) {
        vec3 g = grade(uGradeA, c);
        if (uGrade > 1) g = mix(g, grade(uGradeB, c), uBlend);
        c = mix(c, g, uGradeStrength);
    }
    if (uVignette > 0.0) {
        vec2 centre = vec2(uTarget) * 0.5;
        float r = length((gl_FragCoord.xy - centre) / centre) * 0.70710678;
        float a = uVignette * smoothstep(uVignetteInner, 1.0, r);
        float n = float(max(uVignetteBands, 1));
        float q = clamp(floor(a * n + b + 0.5) / n, 0.0, 1.0);
        c = mix(c, uVignetteColor, q);
    }
    if (uPalette != 0) {
        vec3 q = clamp(c + b * uDither / 255.0, 0.0, 1.0);
        oColor = vec4(texelFetch(uLut, ivec3(floor(q * 63.0 + 0.5)), 0).rgb, 1.0);
        return;
    }
    oColor = vec4(floor(c * 255.0 + 0.5) / 255.0, 1.0);
}
)"},
};

std::optional<gfx::Program> build(std::string_view frag, std::string_view label, std::string* error,
                                  std::string_view vert = "render/fullscreen.vert") {
    const gfx::ShaderLoader load = [](std::string_view path) {
        return GBuffer::builtinShader(path);
    };
    auto vs = gfx::preprocessShader(vert, load, {.stage = gfx::ShaderStage::Vertex, .defines = {}});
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
    if (path == kProjectionGlslPath) return std::string(kProjectionGlsl);
    const auto it = kShaders.find(path);
    if (it == kShaders.end()) return std::nullopt;
    return std::string(it->second);
}

std::unique_ptr<GBuffer> GBuffer::create(std::string* error) {
    auto lighting = build("render/lighting.frag", "lighting", error);
    if (!lighting) return nullptr;
    auto points = build("render/light.frag", "point lights", error, "render/light.vert");
    if (!points) return nullptr;
    auto sprites =
        build("render/light_sprite.frag", "light sprites", error, "render/light_sprite.vert");
    if (!sprites) return nullptr;
    auto blobs = build("render/blob_shadow.frag", "blob shadows", error, "render/blob_shadow.vert");
    if (!blobs) return nullptr;
    auto silhouettes =
        build("render/silhouette.frag", "silhouettes", error, "render/silhouette.vert");
    if (!silhouettes) return nullptr;
    auto sun = build("render/sun_shadow.frag", "sun shadows", error);
    if (!sun) return nullptr;
    auto fog = build("render/fog.frag", "fog", error);
    if (!fog) return nullptr;
    auto bloom = build("render/bloom.frag", "bloom", error);
    if (!bloom) return nullptr;
    auto backdrop = build("render/backdrop.frag", "backdrop", error, "render/backdrop.vert");
    if (!backdrop) return nullptr;
    auto shaft = build("render/shaft.frag", "light shafts", error, "render/shaft.vert");
    if (!shaft) return nullptr;
    auto composite = build("render/composite.frag", "composite", error);
    if (!composite) return nullptr;
    auto resolve = build("render/resolve.frag", "resolve", error);
    if (!resolve) return nullptr;
    auto debug = build("render/debug_view.frag", "debug view", error);
    if (!debug) return nullptr;
    auto g = std::unique_ptr<GBuffer>(new GBuffer());
    g->lighting_ = std::move(*lighting);
    g->lighting_.setSampler("uAlbedo", 0);
    g->lighting_.setSampler("uNormal", 1);
    g->lighting_.setSampler("uShadow", 2);
    g->lighting_.setSampler("uDepth", 3);
    g->lighting_.setFloat("uCloudCover", 0.0f);
    g->fog_ = std::move(*fog);
    g->fog_.setSampler("uDepth", 0);
    g->bloom_ = std::move(*bloom);
    g->bloom_.setSampler("uSource", 0);
    g->bloom_.setSampler("uLower", 1);
    g->backdrop_ = std::move(*backdrop);
    g->backdrop_.setSampler("uPages", 0);
    g->shafts_ = std::move(*shaft);
    g->shafts_.setSampler("uDepth", 0);
    g->pointLights_ = std::move(*points);
    g->pointLights_.setSampler("uAlbedo", 0);
    g->pointLights_.setSampler("uNormal", 1);
    g->pointLights_.setSampler("uDepth", 2);
    g->pointLights_.setUniformBlock("Lights", 0);
    g->lightBuffer_ = gfx::Buffer::create(kMaxLights * 4 * sizeof(glm::vec4), nullptr,
                                          gfx::BufferUsage::Stream, "lights");
    g->lightSprites_ = std::move(*sprites);
    g->lightSprites_.setSampler("uPages", 0);
    g->lightSprites_.setSampler("uAlbedo", 1);
    g->lightSprites_.setSampler("uDepth", 2);
    g->lightSprites_.setUniformBlock("LightSprites", 1);
    g->lightSpriteBuffer_ = gfx::Buffer::create(kMaxLightSprites * 4 * sizeof(glm::vec4), nullptr,
                                                gfx::BufferUsage::Stream, "light sprites");
    g->composite_ = std::move(*composite);
    g->resolve_ = std::move(*resolve);
    g->composite_.setSampler("uAlbedo", 0);
    g->composite_.setSampler("uLight", 1);
    g->composite_.setSampler("uEmissive", 2);
    g->composite_.setSampler("uShadow", 3);
    g->composite_.setSampler("uNormal", 4);
    g->composite_.setFloat("uWetness", 0.0f);
    for (gfx::Program* p : {&g->lighting_, &g->pointLights_}) {
        p->setFloat("uWetness", 0.0f);
        p->setFloat("uWetSpecular", 0.0f);
        p->setFloat("uWaterGlint", 0.0f);
        p->setFloat("uWaterTime", 0.0f);
    }
    g->lighting_.setInt("uWaterOn", 0);
    g->lighting_.setFloat("uWaterSky", 0.0f);
    g->blobs_ = std::move(*blobs);
    g->blobs_.setSampler("uDepth", 0);
    g->blobs_.setUniformBlock("Blobs", 2);
    g->sunShadows_ = std::move(*sun);
    g->sunShadows_.setSampler("uDepth", 0);
    g->sunShadows_.setSampler("uHeightfield", 1);
    g->sunShadows_.setSampler("uNormal", 2);
    g->pointLights_.setSampler("uHeightfield", 3);
    g->pointLights_.setInt("uShadows", 0);
    g->silhouettes_ = std::move(*silhouettes);
    g->silhouettes_.setSampler("uPages", 0);
    g->silhouettes_.setSampler("uDepth", 1);
    g->silhouettes_.setUniformBlock("Silhouettes", 3);
    g->silhouetteBuffer_ = gfx::Buffer::create(kMaxSilhouettes * 5 * sizeof(glm::vec4), nullptr,
                                               gfx::BufferUsage::Stream, "silhouettes");
    g->blobBuffer_ = gfx::Buffer::create(kMaxBlobShadows * 2 * sizeof(glm::vec4), nullptr,
                                         gfx::BufferUsage::Stream, "blob shadows");
    g->resolve_.setSampler("uColor", 0);
    g->resolve_.setSampler("uLut", 1);
    g->resolve_.setSampler("uGradeA", 2);
    g->resolve_.setSampler("uGradeB", 3);
    g->resolve_.setInt("uPalette", 0);
    g->resolve_.setInt("uGrade", 0);
    g->resolve_.setFloat("uVignette", 0.0f);
    g->debugView_ = std::move(*debug);
    g->debugView_.setSampler("uAlbedo", 0);
    g->debugView_.setSampler("uNormal", 1);
    g->debugView_.setSampler("uEmissive", 2);
    g->debugView_.setSampler("uLight", 3);
    g->debugView_.setSampler("uDepth", 4);
    g->debugView_.setSampler("uHeightfield", 5);
    g->empty_ = gfx::VertexArray::create("fullscreen triangle");
    return g;
}

void GBuffer::ensure(glm::ivec2 size, const gfx::Texture& depth) {
    if (geometry_ && albedo_.size() == size && depthId_ == depth.id()) return;
    geometry_ = {}; // framebuffers go before the textures they reference
    lightTarget_ = {};
    colorTarget_ = {};
    shadowTarget_ = {};
    albedo_ = gfx::Texture::create2D(
        {.size = size, .label = "G-buffer A", .group = gfx::TextureGroup::GBuffer});
    normal_ = gfx::Texture::create2D(
        {.size = size, .label = "G-buffer N", .group = gfx::TextureGroup::GBuffer});
    emissive_ = gfx::Texture::create2D(
        {.size = size, .label = "G-buffer E", .group = gfx::TextureGroup::GBuffer});
    light_ = gfx::Texture::create2D({.size = size,
                                     .format = gfx::TextureFormat::RGBA16F,
                                     .label = "light L",
                                     .group = gfx::TextureGroup::Lighting});
    color_ = gfx::Texture::create2D({.size = size,
                                     .format = gfx::TextureFormat::RGBA16F,
                                     .label = "composite C",
                                     .group = gfx::TextureGroup::Lighting});
    shadow_ = gfx::Texture::create2D(
        {.size = size, .label = "shadow S", .group = gfx::TextureGroup::Shadows});
    depthId_ = depth.id();
    depth_ = &depth;
    geometry_ = gfx::Framebuffer::create("G-buffer");
    geometry_.attachColor(0, albedo_);
    geometry_.attachColor(1, normal_);
    geometry_.attachColor(2, emissive_);
    geometry_.attachDepth(depth);
    lightTarget_ = gfx::Framebuffer::create("light");
    lightTarget_.attachColor(0, light_);
    colorTarget_ = gfx::Framebuffer::create("composite");
    colorTarget_.attachColor(0, color_);
    colorTarget_.attachDepth(depth); // tested by the translucent pass, never written
    shadowTarget_ = gfx::Framebuffer::create("shadow");
    shadowTarget_.attachColor(0, shadow_);
}

void GBuffer::drawSilhouettes(std::span<const SilhouetteQuad> silhouettes,
                              const gfx::TextureArray* pages, glm::vec3 sun,
                              const LightView& view) {
    const std::size_t count = std::min(silhouettes.size(), kMaxSilhouettes);
    if (count == 0 || pages == nullptr || !*pages || sun.z < 0.14f) return;
    std::vector<glm::vec4> data;
    data.reserve(count * 5);
    for (std::size_t i = 0; i < count; ++i) {
        const SilhouetteQuad& q = silhouettes[i];
        data.emplace_back(glm::vec4(q.rect));
        data.emplace_back(q.foot, q.ground);
        data.emplace_back(float(q.pivot.x), float(q.pivot.y), float(q.size.x), float(q.size.y));
        data.emplace_back(float(q.uv.x), float(q.uv.y), float(q.page), q.flipX ? 1.0f : 0.0f);
        data.emplace_back(q.strength, 0.0f, 0.0f, 0.0f);
    }
    silhouetteBuffer_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    fullscreenState();
    gfx::state::bindUniformBuffer(3, silhouetteBuffer_.id());
    gfx::state::setBlend(gfx::BlendMode::Min);
    silhouettes_.setIVec2("uTarget", size());
    silhouettes_.setVec2("uOrigin", glm::vec2(view.origin));
    silhouettes_.setVec2("uRange", view.depthRange);
    silhouettes_.setVec2("uK", glm::vec2(sun) / sun.z);
    silhouettes_.bind();
    pages->bind(0);
    depth_->bind(1);
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(count));
    gfx::state::setBlend(gfx::BlendMode::Off);
}

assets::Image GBuffer::readShadow() const {
    shadowTarget_.bind();
    return gfx::readImage(size());
}

glm::ivec4 silhouetteBounds(const SilhouetteQuad& q, glm::vec3 sun, glm::ivec2 origin) {
    const glm::vec2 k = glm::vec2(sun) / std::max(sun.z, 1e-3f);
    const float elev = q.foot.z - q.ground;
    glm::vec2 lo{1e9f};
    glm::vec2 hi{-1e9f};
    for (const float dx : {float(-q.pivot.x), float(q.size.x - q.pivot.x)}) {
        for (const float h : {elev, elev + float(q.pivot.y + 1)}) {
            const glm::vec2 g = glm::vec2(q.foot) + dx * glm::vec2(0.5f, -0.5f) - h * k;
            const glm::vec2 s = project(glm::vec3(g, q.ground)) - glm::vec2(origin);
            lo = glm::min(lo, s);
            hi = glm::max(hi, s);
        }
    }
    const glm::ivec2 a = glm::ivec2(glm::floor(lo)) - 1;
    const glm::ivec2 b = glm::ivec2(glm::ceil(hi)) + 1;
    return {a, b - a};
}

void GBuffer::shadows(std::span<const BlobShadowQuad> blobs, const LightView& view,
                      std::span<const SilhouetteQuad> silhouettes, const gfx::TextureArray* pages,
                      glm::vec3 sun, bool sunShadows, bool softShadows) {
    const gfx::DebugGroup group("shadows");
    shadowTarget_.bind();
    gfx::setViewport(size());
    gfx::clearBuffer(0, glm::vec4(1.0f));
    if (depth_ == nullptr) return;
    drawSilhouettes(silhouettes, pages, sun, view);
    if (sunShadows && view.heightfield != nullptr && sun.z > 0.05f) {
        fullscreenState();
        gfx::state::setBlend(gfx::BlendMode::Min);
        sunShadows_.setIVec2("uTarget", size());
        sunShadows_.setVec2("uOrigin", glm::vec2(view.origin));
        sunShadows_.setVec2("uRange", view.depthRange);
        sunShadows_.setInt("uSoft", softShadows ? 1 : 0);
        sunShadows_.setVec3("uSun", sun);
        sunShadows_.setVec2("uHeightfieldOrigin", view.heightfieldOrigin);
        sunShadows_.bind();
        depth_->bind(0);
        view.heightfield->bind(1);
        normal_.bind(2);
        gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
        gfx::state::setBlend(gfx::BlendMode::Off);
    }
    const std::size_t count = std::min(blobs.size(), kMaxBlobShadows);
    if (count == 0) return;
    std::vector<glm::vec4> data;
    data.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        data.emplace_back(blobs[i].centre, blobs[i].radius);
        data.emplace_back(blobs[i].strength, 0.0f, 0.0f, 0.0f);
    }
    blobBuffer_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    fullscreenState();
    gfx::state::bindUniformBuffer(2, blobBuffer_.id());
    gfx::state::setBlend(gfx::BlendMode::Min);
    blobs_.setInt("uSoft", softShadows ? 1 : 0);
    blobs_.setIVec2("uTarget", size());
    blobs_.setVec2("uOrigin", glm::vec2(view.origin));
    blobs_.setVec2("uRange", view.depthRange);
    blobs_.bind();
    depth_->bind(0);
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(count));
    gfx::state::setBlend(gfx::BlendMode::Off);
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

void GBuffer::light(const SceneLight& light, std::span<const PointLight> lights,
                    const LightView& view) {
    const gfx::DebugGroup group("lighting");
    lightTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    lighting_.setVec3("uSky", light.sky);
    lighting_.setVec3("uGround", light.ground);
    lighting_.setVec3("uSunDirection", light.sunDirection);
    lighting_.setVec3("uSun", light.sun);
    lighting_.setFloat("uWrap", light.wrap);
    lighting_.setFloat("uWetness", std::clamp(light.wetness, 0.0f, 1.0f));
    lighting_.setFloat("uWetSpecular", std::max(light.wetSpecular, 0.0f));
    const bool clouds = light.clouds.cover > 0.0f && depth_ != nullptr;
    const bool water = (light.waterGlint > 0.0f || light.waterSky > 0.0f) && depth_ != nullptr;
    lighting_.setFloat("uCloudCover", clouds ? light.clouds.cover : 0.0f);
    if (clouds) {
        lighting_.setFloat("uCloudStrength", light.clouds.strength);
        lighting_.setFloat("uCloudHeight", light.clouds.height);
        lighting_.setFloat("uCloudScale", std::max(light.clouds.scale, 1.0f));
        lighting_.setFloat("uCloudSoftness", light.clouds.softness);
        lighting_.setVec2("uCloudOffset", light.clouds.offset);
    }
    lighting_.setInt("uWaterOn", water ? 1 : 0);
    lighting_.setFloat("uWaterGlint", light.waterGlint);
    lighting_.setFloat("uWaterSky", light.waterSky);
    lighting_.setFloat("uWaterTime", light.time);
    if (clouds || water) {
        lighting_.setIVec2("uTarget", size());
        lighting_.setVec2("uOrigin", glm::vec2(view.origin));
        lighting_.setVec2("uRange", view.depthRange);
    }
    lighting_.bind();
    albedo_.bind(0);
    normal_.bind(1);
    shadow_.bind(2);
    if (clouds || water) depth_->bind(3);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);

    const std::size_t count = std::min(lights.size(), kMaxLights);
    if (count == 0 || depth_ == nullptr) return;
    std::vector<glm::vec4> data;
    data.reserve(count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        const PointLight& l = lights[i];
        data.emplace_back(l.position, l.radius);
        data.emplace_back(l.color, 0.0f);
        data.emplace_back(l.direction, l.cosOuter);
        data.emplace_back(l.cosInner, l.shadows ? 1.0f : 0.0f,
                          std::isfinite(l.falloff) ? std::clamp(l.falloff, 0.f, 64.f) : 8.f, 0.0f);
    }
    lightBuffer_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    gfx::state::bindUniformBuffer(0, lightBuffer_.id());
    gfx::state::setBlend(gfx::BlendMode::Additive);
    pointLights_.setIVec2("uTarget", size());
    pointLights_.setVec2("uOrigin", glm::vec2(view.origin));
    pointLights_.setVec2("uRange", view.depthRange);
    pointLights_.setInt("uShadows", view.heightfield != nullptr ? 1 : 0);
    pointLights_.setFloat("uWetness", std::clamp(light.wetness, 0.0f, 1.0f));
    pointLights_.setFloat("uWetSpecular", std::max(light.wetSpecular, 0.0f));
    pointLights_.setFloat("uWaterGlint", light.waterGlint);
    pointLights_.setFloat("uWaterTime", light.time);
    pointLights_.setVec2("uHeightfieldOrigin", view.heightfieldOrigin);
    pointLights_.bind();
    albedo_.bind(0);
    normal_.bind(1);
    depth_->bind(2);
    if (view.heightfield != nullptr) view.heightfield->bind(3);
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(count));
    gfx::state::setBlend(gfx::BlendMode::Off);
}

void GBuffer::lightSprites(std::span<const LightSpriteQuad> sprites, const gfx::TextureArray& pages,
                           const LightView& view) {
    const std::size_t count = std::min(sprites.size(), kMaxLightSprites);
    if (count == 0 || depth_ == nullptr || !pages) return;
    const gfx::DebugGroup group("light sprites");
    std::vector<glm::vec4> data;
    data.reserve(count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        const LightSpriteQuad& q = sprites[i];
        data.emplace_back(glm::vec4(q.rect));
        data.emplace_back(float(q.uv.x), float(q.uv.y), float(q.page), q.flipX ? 1.0f : 0.0f);
        data.emplace_back(q.color, 0.0f);
        data.emplace_back(q.zMin, q.zMax, 0.0f, 0.0f);
    }
    lightSpriteBuffer_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    lightTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    gfx::state::bindUniformBuffer(1, lightSpriteBuffer_.id());
    gfx::state::setBlend(gfx::BlendMode::Additive);
    lightSprites_.setIVec2("uTarget", size());
    lightSprites_.setVec2("uOrigin", glm::vec2(view.origin));
    lightSprites_.setVec2("uRange", view.depthRange);
    lightSprites_.bind();
    pages.bind(0);
    albedo_.bind(1);
    depth_->bind(2);
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(count));
    gfx::state::setBlend(gfx::BlendMode::Off);
}

void GBuffer::composite(const Banding& banding, float wetness) {
    const gfx::DebugGroup group("composite");
    composite_.setFloat("uWetness", std::clamp(wetness, 0.0f, 1.0f));
    composite_.setInt("uBands", std::max(banding.bands, 0));
    composite_.setFloat("uDither", banding.dither);
    composite_.setIVec2("uOrigin", banding.origin);
    composite_.setInt("uTargetHeight", size().y);
    colorTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    composite_.bind();
    albedo_.bind(0);
    light_.bind(1);
    emissive_.bind(2);
    shadow_.bind(3);
    normal_.bind(4);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

void GBuffer::fog(const Fog& fog, const LightView& view) {
    if (fog.cap <= 0.0f || fog.density <= 0.0f || fog.max <= 0.0f || depth_ == nullptr) return;
    const gfx::DebugGroup group("fog");
    colorTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    gfx::state::setBlend(gfx::BlendMode::Alpha);
    fog_.setIVec2("uTarget", size());
    fog_.setVec2("uOrigin", glm::vec2(view.origin));
    fog_.setVec2("uRange", view.depthRange);
    fog_.setVec3("uFogColor", fog.color);
    fog_.setFloat("uFogHeight", fog.height);
    fog_.setFloat("uFogDensity", fog.density);
    fog_.setFloat("uFogCap", std::clamp(fog.cap, 0.0f, 1.0f));
    fog_.setFloat("uFogMax", std::min(fog.max, 1.0f));
    fog_.setFloat("uFogNoise", std::clamp(fog.noise, 0.0f, 1.0f));
    fog_.setFloat("uFogScale", std::max(fog.scale, 1.0f));
    fog_.setVec2("uFogOffset", fog.offset);
    fog_.setInt("uFogBands", std::max(fog.bands, 0));
    fog_.bind();
    depth_->bind(0);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    gfx::state::setBlend(gfx::BlendMode::Off);
}

void GBuffer::backdrops(std::span<const BackdropQuad> layers, const gfx::TextureArray& pages) {
    if (layers.empty() || !pages) return;
    const gfx::DebugGroup group("backdrops");
    geometry_.bind();
    gfx::setViewport(size());
    gfx::state::setScissor(std::nullopt);
    gfx::state::setBlend(gfx::BlendMode::Off);
    gfx::state::setDepthTest(true);
    gfx::state::setDepthFunc(gfx::DepthFunc::LessEqual);
    gfx::state::setDepthWrite(false);
    backdrop_.setIVec2("uTarget", size());
    backdrop_.bind();
    pages.bind(0);
    for (const BackdropQuad& b : layers.first(std::min(layers.size(), kMaxBackdrops))) {
        if (b.size.x <= 0 || b.size.y <= 0) continue;
        backdrop_.setIVec2("uPos", b.pos);
        backdrop_.setIVec2("uUv", b.uv);
        backdrop_.setIVec2("uSize", b.size);
        backdrop_.setInt("uPage", b.page);
        backdrop_.setIVec2("uRepeat", {b.repeatX ? 1 : 0, b.repeatY ? 1 : 0});
        backdrop_.setVec4("uTint", b.tint);
        gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    }
    gfx::state::setDepthWrite(true);
    gfx::state::setDepthTest(false);
}

void GBuffer::lightShafts(std::span<const LightShaftQuad> shafts, const LightView& view,
                          float seconds) {
    if (shafts.empty() || depth_ == nullptr) return;
    const gfx::DebugGroup group("light shafts");
    colorTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    gfx::state::setBlend(gfx::BlendMode::Additive);
    shafts_.setIVec2("uTarget", size());
    shafts_.setVec2("uOrigin", glm::vec2(view.origin));
    shafts_.setVec2("uRange", view.depthRange);
    shafts_.setFloat("uTime", seconds);
    shafts_.bind();
    depth_->bind(0);
    for (const LightShaftQuad& q : shafts.first(std::min(shafts.size(), kMaxLightShafts))) {
        const float top = q.foot.y - q.length;
        const float x0 = std::min(q.foot.x, q.foot.x + q.slant * q.length) - 0.5f * q.width;
        const float x1 = std::max(q.foot.x, q.foot.x + q.slant * q.length) + 0.5f * q.width;
        shafts_.setVec4("uBounds", {std::floor(x0) - 1.0f, std::floor(top) - 1.0f,
                                    std::ceil(x1 - x0) + 2.0f, std::ceil(q.length) + 2.0f});
        shafts_.setVec2("uFoot", q.foot);
        shafts_.setFloat("uPlane", q.plane);
        shafts_.setFloat("uWidth", std::max(q.width, 1.0f));
        shafts_.setFloat("uLength", std::max(q.length, 1.0f));
        shafts_.setFloat("uSlant", q.slant);
        shafts_.setFloat("uNoise", std::clamp(q.noise, 0.0f, 1.0f));
        shafts_.setInt("uBands", std::max(q.bands, 0));
        shafts_.setVec3("uColor", q.color);
        gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4);
    }
    gfx::state::setBlend(gfx::BlendMode::Off);
}

void GBuffer::bloom(const Bloom& bloom) {
    if (bloom.cap <= 0.0f || bloom.intensity <= 0.0f) return;
    const gfx::DebugGroup group("bloom");
    // Levels at ½, ¼ and ⅛ size (rounded up), and the upsampled ¼ and ½.
    glm::ivec2 level = size();
    for (int i = 0; i < kBloomLevels; ++i) {
        level = (level + 1) / 2;
        if (bloomDown_[i].size() != level) {
            bloomDownTarget_[i] = {};
            bloomDown_[i] = gfx::Texture::create2D({.size = level,
                                                    .format = gfx::TextureFormat::RGBA16F,
                                                    .label = "bloom down",
                                                    .group = gfx::TextureGroup::Bloom});
            bloomDownTarget_[i] = gfx::Framebuffer::create("bloom down");
            bloomDownTarget_[i].attachColor(0, bloomDown_[i]);
            if (i < kBloomLevels - 1) {
                bloomUpTarget_[i] = {};
                bloomUp_[i] = gfx::Texture::create2D({.size = level,
                                                      .format = gfx::TextureFormat::RGBA16F,
                                                      .label = "bloom up",
                                                      .group = gfx::TextureGroup::Bloom});
                bloomUpTarget_[i] = gfx::Framebuffer::create("bloom up");
                bloomUpTarget_[i].attachColor(0, bloomUp_[i]);
            }
        }
    }
    fullscreenState();
    bloom_.setFloat("uBloomCap", std::clamp(bloom.cap, 0.0f, 64.0f));
    bloom_.setFloat("uSpread", std::clamp(bloom.spread, 0.0f, 1.0f));
    bloom_.setFloat("uThreshold", std::max(bloom.threshold, 0.0f));
    bloom_.bind();
    const auto pass = [&](const gfx::Framebuffer& target, glm::ivec2 sz, int mode,
                          const gfx::Texture& source, const gfx::Texture* lower) {
        target.bind();
        gfx::setViewport(sz);
        bloom_.setInt("uMode", mode);
        bloom_.bind();
        source.bind(0);
        if (lower != nullptr) lower->bind(1);
        gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    };
    pass(bloomDownTarget_[0], bloomDown_[0].size(), 0, emissive_, nullptr);
    for (int i = 1; i < kBloomLevels; ++i) {
        pass(bloomDownTarget_[i], bloomDown_[i].size(), 1, bloomDown_[i - 1], nullptr);
    }
    // Up: ¼ = ¼ + up(⅛), ½ = ½ + up(¼).
    for (int i = kBloomLevels - 2; i >= 0; --i) {
        const gfx::Texture& lower = i == kBloomLevels - 2 ? bloomDown_[i + 1] : bloomUp_[i + 1];
        pass(bloomUpTarget_[i], bloomUp_[i].size(), 2, bloomDown_[i], &lower);
    }
    colorTarget_.bind();
    gfx::setViewport(size());
    gfx::state::setBlend(gfx::BlendMode::Additive);
    bloom_.setInt("uMode", 3);
    bloom_.setFloat("uIntensity", bloom.intensity);
    bloom_.setInt("uBands", std::max(bloom.bands, 0));
    bloom_.setIVec2("uOrigin", bloom.origin);
    bloom_.setIVec2("uTarget", size());
    bloom_.bind();
    bloomUp_[0].bind(1);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    gfx::state::setBlend(gfx::BlendMode::Off);
}

void GBuffer::beginTranslucent() {
    colorTarget_.bind();
    gfx::setViewport(size());
    gfx::state::setScissor(std::nullopt);
}

void GBuffer::debugView(DebugView view, const LightView& lightView,
                        const gfx::Texture* heightfield) {
    if (view == DebugView::Final || depth_ == nullptr) return;
    if (view == DebugView::Heightfield && heightfield == nullptr) return;
    const gfx::DebugGroup group("debug view");
    colorTarget_.bind();
    gfx::setViewport(size());
    fullscreenState();
    debugView_.setInt("uView", static_cast<int>(view));
    debugView_.setIVec2("uTarget", size());
    debugView_.setVec2("uOrigin", glm::vec2(lightView.origin));
    debugView_.setVec2("uRange", lightView.depthRange);
    debugView_.bind();
    albedo_.bind(0);
    normal_.bind(1);
    emissive_.bind(2);
    light_.bind(3);
    depth_->bind(4);
    if (heightfield != nullptr) heightfield->bind(5);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

void GBuffer::resolve(const ResolveView& view) {
    const gfx::DebugGroup group("resolve");
    fullscreenState();
    resolve_.setIVec2("uTarget", size());
    resolve_.setIVec2("uOrigin", view.origin);
    const int grade = view.gradeA == nullptr ? 0 : (view.gradeB == nullptr ? 1 : 2);
    resolve_.setFloat("uExposure", std::exp2(std::clamp(view.exposure, -8.0f, 8.0f)));
    resolve_.setFloat("uGradeStrength", std::clamp(view.gradeStrength, 0.0f, 1.0f));
    resolve_.setInt("uGrade", grade);
    if (grade > 0) view.gradeA->bind(2);
    if (grade > 1) {
        view.gradeB->bind(3);
        resolve_.setFloat("uBlend", view.gradeBlend);
    }
    resolve_.setFloat("uVignette", std::max(view.vignette, 0.0f));
    if (view.vignette > 0.0f) {
        resolve_.setVec3("uVignetteColor", view.vignetteColor);
        resolve_.setFloat("uVignetteInner", view.vignetteInner);
        resolve_.setInt("uVignetteBands", view.vignetteBands);
    }
    resolve_.setInt("uPalette", view.palette != nullptr ? 1 : 0);
    if (view.palette != nullptr) {
        resolve_.setFloat("uDither", view.dither);
        view.palette->bind(1);
    }
    resolve_.bind();
    color_.bind(0);
    gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
}

} // namespace obskur::render
