#pragma once

// The deferred targets and the passes that read them (ARCHITECTURE.md §9.5, §9.6, §9.11,
// roadmap M5.1). Opaque quads and terrain chunks draw into the G-buffer: A (albedo, a = material
// id), N (encoded world normal, a = specular), E (emissive, a = flags) and the depth texture,
// which is the low-resolution output's own so depth read-back and later passes share it. The
// lighting pass fills L (RGBA16F); the composite writes C = decode(A) · L + decode(E) in linear
// space (RGBA16F), and the resolve encodes C to sRGB into the low-resolution target.
//
// The sRGB decode and encode are the exact piecewise curves, and the resolve rounds to the
// nearest 8-bit code, so at neutral light (L = 1, no emissive) every texel survives the round
// trip through RGBA16F unchanged: the neutral-light identity (§9.11, invariant 3).

#include "gfx/buffer.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace obskur::render {

// The encoded normal the G-buffer is cleared to and quads write until normal maps arrive (M5.2):
// straight up, (0, 0, 1) · 0.5 + 0.5, no specular.
inline constexpr glm::vec4 kDefaultNormalTexel{128.0f / 255.0f, 128.0f / 255.0f, 1.0f, 0.0f};

// Cloud shadows in the sun term (§9.10, roadmap M7.4): a noise layer at `height`, in cells of
// `scale` world units drifted by `offset`, covers `cover` of the sky (0: off); where the ray
// toward the sun crosses a cloud the sun loses `strength`. Edges are dithered over `softness`.
struct CloudShadows {
    float cover = 0.0f;
    float strength = 0.6f;
    float height = 256.0f;
    float scale = 160.0f;
    float softness = 0.08f;
    glm::vec2 offset{0.0f};
};

// The light of pass 3 (§9.7), linear RGB: hemisphere ambient from groundLight (normal down) to
// skyLight (normal up), plus the sun: sunLight × max((N·sunDirection + wrap) / (1 + wrap), 0)
// × shadows × clouds.
struct SceneLight {
    glm::vec3 sky{0.0f};
    glm::vec3 ground{0.0f};
    glm::vec3 sunDirection{0.0f, 0.0f, 1.0f};
    glm::vec3 sun{0.0f};
    float wrap = 0.0f;
    CloudShadows clouds{};
    // Wet ground (§9.10, M8.4): how wet surfaces facing up are (0: dry) and the strength of
    // their glint at full wetness, for the sun and the point lights.
    float wetness = 0.0f;
    float wetSpecular = 0.0f;
    // Water (§11): how far its normal ripples for glints (0: flat), the share of the sky light
    // it reflects, and the seconds its ripple pattern has drifted.
    float waterGlint = 0.0f;
    float waterSky = 0.0f;
    float time = 0.0f;
};

// A backdrop layer (§9.10, roadmap M7.5): an atlas region drawn one texel per pixel with its
// top-left at `pos` (target pixels, y down), repeated across x and/or y, into the G-buffer's
// background (where the depth is still the maximum) as unlit albedo times `tint` (0–1).
struct BackdropQuad {
    glm::ivec2 pos{0, 0};
    glm::ivec2 uv{0, 0};
    glm::ivec2 size{0, 0};
    int page = 0;
    bool repeatX = true;
    bool repeatY = false;
    glm::vec4 tint{1.0f};
};
inline constexpr std::size_t kMaxBackdrops = 8;

// A light shaft (§9.10, roadmap M7.5): a band of light from `foot` (target pixels, y down)
// `length` pixels up, `width` across, leaning `slant` pixels right per pixel up, added into C as
// color (linear, scaled) × a falloff that is strongest at the top, broken by `noise` and
// quantised to `bands` steps. Surfaces whose world x + y exceeds `plane` (in front of the
// shaft's vertical plane) hide it.
struct LightShaftQuad {
    glm::vec2 foot{0.0f};
    float plane = 0.0f;
    float width = 12.0f;
    float length = 72.0f;
    float slant = 0.5f;
    float noise = 0.5f;
    int bands = 3;
    glm::vec3 color{1.0f};
};
inline constexpr std::size_t kMaxLightShafts = 32;

// Pixel bloom (§9.5 pass 8, §9.11, roadmap M7.6): emissive texels (E, times their sprite's
// emissive strength) brighter than `threshold` are blurred down to ½, ¼ and ⅛ size and back up,
// then added into C × intensity, quantised to `bands` steps of perceived brightness with a
// Bayer dither anchored to the world at `origin` (0: smooth), so halos stay pixel art.
// intensity 0: off.
struct Bloom {
    float cap = 64.0f;
    float spread = 1.0f;
    float intensity = 0.0f;
    float threshold = 0.05f;
    int bands = 4;
    glm::ivec2 origin{0, 0};
};
inline constexpr int kBloomLevels = 3;

// Height fog (§9.10, roadmap M7.4), blended over C: a surface `d` below `height` (world z) is
// covered by max · (1 − e^(−density · d)) of `color` (linear, already lit), thinned by up to
// `noise` in patches of `scale` world units drifted by `offset`, and quantised to `bands` steps
// with a world-anchored Bayer dither (0: smooth). density 0: off.
struct Fog {
    float cap = 1.0f;
    glm::vec3 color{1.0f};
    float height = 12.0f;
    float density = 0.0f;
    float max = 0.8f;
    float noise = 0.0f;
    float scale = 48.0f;
    glm::vec2 offset{0.0f};
    int bands = 0;
};

// A point or spot light for pass 3 (§9.7), in world space, colour linear × intensity. A point
// light has cosOuter ≤ −1.
struct PointLight {
    glm::vec3 position{0.0f};
    float radius = 64.0f;
    glm::vec3 color{1.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
    float cosOuter = -2.0f;
    float cosInner = -2.0f;
    bool shadows = false; // ray-marched through LightView::heightfield (§9.8)
    float falloff = 8.0f;
};
inline constexpr std::size_t kMaxLights = 128;

// A light sprite for pass 3 (§9.7, roadmap M5.7): an atlas region drawn one texel per pixel at
// rect (target pixels, top-left, y down), adding decode(rgb) × alpha × color (linear, with the
// intensity) to lit pixels whose world height lies in [zMin, zMax].
struct LightSpriteQuad {
    glm::ivec4 rect{0, 0, 0, 0}; // x, y, w, h
    glm::ivec2 uv{0, 0}; // the region's top-left texel
    int page = 0;
    bool flipX = false;
    glm::vec3 color{1.0f};
    float zMin = 0.0f;
    float zMax = 0.0f;
};
inline constexpr std::size_t kMaxLightSprites = 128;

// A blob shadow for the shadow pass (§9.8, roadmap M6.1): a flat disc of `radius` at `centre`
// (its z is the ground height), darkening S by `strength` where the visible surface is that
// ground: within 1.5 nearness units of the disc's plane at the pixel (a sprite standing on it
// is 2 nearer one row up, so its feet stay unshadowed).
struct BlobShadowQuad {
    glm::vec3 centre{0.0f};
    float radius = 6.0f;
    float strength = 0.5f;
};
inline constexpr std::size_t kMaxBlobShadows = 256;

// A sprite's silhouette shadow (§9.8, roadmap M6.2): its texels sheared onto the ground at
// `ground` along the sun: an upright texel at height h above the ground falls at
// −h · sun.xy / sun.z. rect bounds it on screen (target pixels, top-left, y down); the region is
// the sprite's frame in the atlas, pivot its foot texel. It removes `strength` of the sun's light
// (S.g) where the visible surface is that ground.
struct SilhouetteQuad {
    glm::ivec4 rect{0, 0, 0, 0};
    glm::vec3 foot{0.0f};
    float ground = 0.0f;
    glm::ivec2 pivot{0, 0};
    glm::ivec2 size{0, 0};
    glm::ivec2 uv{0, 0};
    int page = 0;
    bool flipX = false;
    float strength = 1.0f;
};
inline constexpr std::size_t kMaxSilhouettes = 128;

// The screen bounds of a silhouette's shadow for the sun direction `sun` (toward the sun), in
// target pixels relative to `origin`: the sheared frame's corners projected at the ground.
glm::ivec4 silhouetteBounds(const SilhouetteQuad& q, glm::vec3 sun, glm::ivec2 origin);

// Where the frame is: the projected world point at the framebuffer's top-left corner and the
// depth range (§4.3), for reconstructing positions from depth (§4.4).
// What the resolve does after encoding C to 8-bit sRGB (§9.11): grading through one or two LUTs
// (null: identity; M7.2), the vignette (M7.2), then palette mode (null: off; M7.1). origin is
// the frame's top-left in projected pixels, which anchors the Bayer dithers to the world.
struct ResolveView {
    float exposure = 0.0f;
    float gradeStrength = 1.0f;
    const gfx::Texture3D* gradeA = nullptr;
    const gfx::Texture3D* gradeB = nullptr;
    float gradeBlend = 0.0f; // 0: A, 1: B
    float vignette = 0.0f; // strength at the corners; 0: off
    glm::vec3 vignetteColor{0.0f}; // sRGB 0–1
    float vignetteInner = 0.45f;
    int vignetteBands = 4;
    const gfx::Texture3D* palette = nullptr;
    float dither = 0.0f; // palette dither, sRGB codes
    glm::ivec2 origin{0, 0};
};

struct LightView {
    glm::ivec2 origin{0, 0};
    glm::vec2 depthRange{0.0f, 1.0f};
    // The shadow heightfield (§9.8) and the world xy of its texel (0, 0); null: no shadows.
    const gfx::Texture* heightfield = nullptr;
    glm::vec2 heightfieldOrigin{0.0f};
};

// Light banding in the composite (§9.7, roadmap M5.5): the light's intensity (its largest
// channel) is quantised to `bands` even steps of perceived brightness (intensity^(1/2.2)) per
// unit (0: off), after an ordered 4×4 Bayer offset of `dither` bands; the hue is kept. origin is
// the framebuffer's top-left corner in projected world pixels, which anchors the pattern to the
// world. Unlit texels are not banded.
struct Banding {
    int bands = 0;
    float dither = 1.0f;
    glm::ivec2 origin{0, 0};
};

// The render debug panel's buffer views (§9.12, roadmap M5.8): what the debug-view pass writes
// over C. Final leaves the frame alone.
enum class DebugView : std::uint8_t {
    Final = 0,
    Albedo, // A as drawn (unlit texels too): the art without light
    Normals, // N's encoded normal, n · 0.5 + 0.5
    Nearness, // depth as grey: nearer is brighter, the background black
    Height, // world z rebuilt from depth, in 8-unit bands of a hue ramp; the background black
    Light, // L, clamped to 1 (unlit texels show white)
    Emissive, // E
    // The shadow heightfield (§9.8), top-down, one texel per pixel around the frame's centre
    // (world x to the right, y down): occupied texels in 8-unit hue bands of their top, lighter
    // where the span floats above the ground (a canopy); empty texels black.
    Heightfield,
};
inline constexpr int kDebugViewCount = 8;
// The view's name in the panel.
constexpr const char* debugViewName(DebugView view) {
    switch (view) {
    case DebugView::Final:
        return "Final";
    case DebugView::Albedo:
        return "Albedo";
    case DebugView::Normals:
        return "Normals";
    case DebugView::Nearness:
        return "Nearness";
    case DebugView::Height:
        return "Height";
    case DebugView::Light:
        return "Light";
    case DebugView::Emissive:
        return "Emissive";
    case DebugView::Heightfield:
        return "Heightfield";
    }
    return "?";
}

// The G-buffer's material ids (A's alpha, §9.6). Unlit texels take neutral light: the
// background is cleared unlit.
inline constexpr std::uint8_t kMaterialDefault = 0;
inline constexpr std::uint8_t kMaterialWater = 1; // reflects and glints (M8.5)
inline constexpr std::uint8_t kMaterialUnlit = 255;

class GBuffer {
public:
    // Builds the composite and resolve programs. Needs a current GL 3.3 context.
    static std::unique_ptr<GBuffer> create(std::string* error);

    // Makes the targets `size`, re-creating them when the size or the depth texture changed.
    // depth is the output's depth texture, attached as the G-buffer's depth.
    void ensure(glm::ivec2 size, const gfx::Texture& depth);

    // Binds the G-buffer for drawing and clears it: A to the background colour (unlit), N to the
    // default normal, E to black, depth to 1.
    void beginGeometry(const glm::vec4& background);
    // Fills L with a uniform light (linear RGB): (1, 1, 1) is neutral.
    void fillLight(const glm::vec3& light);
    // Lights L from N: hemisphere ambient and the sun; unlit texels get (1, 1, 1). Then adds
    // each point or spot light (at most kMaxLights) as a screen quad over its bounds
    // [sx ± 1.415·r] × [sy ± 1.225·r], with the world position of every pixel rebuilt from depth.
    void light(const SceneLight& light, std::span<const PointLight> lights = {},
               const LightView& view = {});
    // Adds light sprites (at most kMaxLightSprites) into L after light(); pages is the atlas
    // they sample. Unlit pixels are left alone.
    void lightSprites(std::span<const LightSpriteQuad> sprites, const gfx::TextureArray& pages,
                      const LightView& view);
    // The shadow pass (§9.8): clears S to 1 (no shadow), then draws blob shadows (at most
    // kMaxBlobShadows) into S.r and silhouettes (at most kMaxSilhouettes, sampling pages) into
    // S.g, with GL_MIN so overlaps keep the darker. S.r multiplies the light of every lit texel
    // in the composite; S.g the sun's light in the lighting pass. sun points toward the sun;
    // silhouettes are skipped while it is lower than about 8°.
    // With sunShadows and view.heightfield, it also ray-marches every pixel toward the sun
    // through the heightfield (24 steps of 4 units from a world-anchored Bayer offset, §9.8)
    // and writes 0 into S.g where something blocks it: dithered penumbrae.
    void shadows(std::span<const BlobShadowQuad> blobs, const LightView& view,
                 std::span<const SilhouetteQuad> silhouettes = {},
                 const gfx::TextureArray* pages = nullptr, glm::vec3 sun = {0.0f, 0.0f, 1.0f},
                 bool sunShadows = false, bool softShadows = false);
    // C = decode(A) · band(L · S) + decode(E).
    // wetness (0–1, M8.4) darkens the albedo of surfaces facing up by up to 40 %.
    void composite(const Banding& banding = {}, float wetness = 0.0f);
    // The atmosphere pass's height fog (§9.10): blends fog over C where the opaque surface lies
    // below fog.height. Does nothing while fog.density is 0.
    void fog(const Fog& fog, const LightView& view);
    // Draws backdrop layers (at most kMaxBackdrops, farthest first) into the G-buffer's
    // background after the geometry; pages is the atlas they sample.
    void backdrops(std::span<const BackdropQuad> layers, const gfx::TextureArray& pages);
    // Adds light shafts (at most kMaxLightShafts) into C; seconds drives their streaks.
    void lightShafts(std::span<const LightShaftQuad> shafts, const LightView& view, float seconds);
    // Adds pixel bloom from E into C; does nothing while bloom.intensity is 0.
    void bloom(const Bloom& bloom);
    // Binds C with the opaque depth for the translucent pass (§9.9), which blends over it.
    void beginTranslucent();
    // The uniform buffer of point and spot lights that light() filled.
    std::uint32_t lightBuffer() const { return lightBuffer_.id(); }
    // Overwrites C with a buffer view (§9.12) so the resolve shows it: each view's 8-bit codes
    // reach the target unchanged. Does nothing for DebugView::Final.
    void debugView(DebugView view, const LightView& lightView,
                   const gfx::Texture* heightfield = nullptr);
    // Encodes C to sRGB into the bound draw framebuffer (the low-resolution target), covering
    // the viewport.
    void resolve(const ResolveView& view = {});

    // Reads a G-buffer colour target back (0 = A, 1 = N, 2 = E): RGBA8, rows top to bottom, as
    // the last frame left it. For tests and the debug views (§9.12).
    assets::Image read(std::uint32_t target) const;

    glm::ivec2 size() const { return albedo_.size(); }
    const gfx::Texture& albedo() const { return albedo_; }
    const gfx::Texture& normal() const { return normal_; }
    const gfx::Texture& emissive() const { return emissive_; }
    const gfx::Texture& light() const { return light_; }
    const gfx::Texture& color() const { return color_; }
    const gfx::Texture& shadow() const { return shadow_; }
    // Reads S back (RGBA8, rows top to bottom), as the last frame left it. For tests.
    assets::Image readShadow() const;
    const gfx::Framebuffer& geometryFramebuffer() const { return geometry_; }

    // The built-in source of one of these passes' shaders ("render/composite.frag", ...).
    static std::optional<std::string> builtinShader(std::string_view path);

private:
    GBuffer() = default;
    void drawSilhouettes(std::span<const SilhouetteQuad> silhouettes,
                         const gfx::TextureArray* pages, glm::vec3 sun, const LightView& view);

    gfx::Texture albedo_;
    gfx::Texture normal_;
    gfx::Texture emissive_;
    gfx::Texture light_;
    gfx::Texture color_;
    gfx::Texture shadow_;
    gfx::Framebuffer shadowTarget_;
    gfx::Program blobs_;
    gfx::Buffer blobBuffer_;
    gfx::Program silhouettes_;
    gfx::Program sunShadows_;
    gfx::Buffer silhouetteBuffer_;
    std::uint32_t depthId_ = 0;
    gfx::Framebuffer geometry_;
    gfx::Framebuffer lightTarget_;
    gfx::Framebuffer colorTarget_;
    gfx::VertexArray empty_;
    gfx::Program lighting_;
    gfx::Program pointLights_;
    gfx::Buffer lightBuffer_;
    gfx::Program lightSprites_;
    gfx::Buffer lightSpriteBuffer_;
    const gfx::Texture* depth_ = nullptr;
    gfx::Program composite_;
    gfx::Program fog_;
    gfx::Program bloom_;
    gfx::Texture bloomDown_[kBloomLevels];
    gfx::Framebuffer bloomDownTarget_[kBloomLevels];
    gfx::Texture bloomUp_[kBloomLevels - 1];
    gfx::Framebuffer bloomUpTarget_[kBloomLevels - 1];
    gfx::Program backdrop_;
    gfx::Program shafts_;
    gfx::Program debugView_;
    gfx::Program resolve_;
};

} // namespace obskur::render
