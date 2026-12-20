#pragma once

// The instanced quad batcher (ARCHITECTURE.md §9.3, roadmap M1.4): uploads a RenderList into one
// persistent, grow-only instance buffer and draws each batch with one instanced draw of a
// four-vertex strip. The vertex shader places the integer rect without scaling it and the
// fragment shader fetches texels with integer maths, so every texel lands exactly on one pixel.

#include "core/projection.hpp"
#include "gfx/buffer.hpp"
#include "gfx/program.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "render/gbuffer.hpp"
#include "render/quad.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::render {

// Where the batcher draws: the bound framebuffer's size, the projected world point at its top-left
// pixel corner (CameraView::origin), and the depth range of the view (§4.3).
// The wind field for ground cover (M8.3), which the vertex shader evaluates per tuft each
// frame: the same terms as fx::swayAt, plus up to kMaxBenders actors that bend cover away.
inline constexpr int kMaxBenders = 16;
struct QuadWind {
    glm::vec2 wind{0.0f, 0.0f}; // Environment::windX, windY
    float gust = 0.0f;          // windGust
    float turns = 0.0f;         // seconds · windGustHz, wrapped to [0, 1)
    float scale = 96.0f;        // windGustScale
    float swayPer = 6.0f;       // windSway
    int benderCount = 0;
    std::array<glm::vec4, kMaxBenders> benders{}; // foot xyz, radius
};

// Palette fx (§9.11, M8.6): the tables texture (32 × 270 RGBA8: rows 0–14 the cycle tables'
// keys, rows 15–269 the swap tables, from-colours in columns 0–15 and to-colours in 16–31, alpha
// 255 on the pairs in use) and each cycle table's key count and current step.
inline constexpr int kPaletteTextureWidth = 32;
inline constexpr int kPaletteTextureRows = 15 + 255;
struct QuadPalette {
    const gfx::Texture* tables = nullptr;
    std::array<int, 15> counts{};
    std::array<int, 15> steps{};
};

// Occlusion reveal (§4.6, M8.7): quads with kFlagReveal dither out pixels nearer than
// `nearness` within `radius` pixels of `centre` (target pixels, y down): `strength` of them in
// the inner 60 %, fading to none at the edge.
struct QuadReveal {
    glm::vec2 centre{0.0f, 0.0f};
    float radius = 28.0f;
    float strength = 0.75f;
    float nearness = 0.0f;
};

struct QuadView {
    glm::ivec2 target{0, 0};
    glm::ivec2 origin{0, 0};
    DepthRange depth{};
    // The animation clock for animated tiles (§10.4), in ms. The engine runs it from fixed
    // steps, so a frame depends only on the step count.
    int timeMs = 0;
    float flashIntensity = 1.0f; // white hit silhouette, 0 disables it
    // The wind for ground cover; null: calm, nothing bends.
    const QuadWind* wind = nullptr;
    // Palette cycle and swap tables; null: none apply.
    const QuadPalette* palette = nullptr;
    // The reveal focus; null: nothing reveals.
    const QuadReveal* reveal = nullptr;
};

struct QuadBatcherStats {
    std::size_t quads = 0; // instances drawn by the last draw()
    std::size_t translucentQuads = 0; // instances drawn by the last drawTranslucent()
    std::size_t reflectionQuads = 0; // instances drawn by the last drawReflections()
    std::size_t batches = 0; // draw calls issued by the last draw()
    std::size_t capacity = 0; // instances the GPU buffer holds
    std::uint64_t growths = 0; // times the GPU buffer had to grow, since creation
};

// Quads uploaded once into their own static buffer: a terrain chunk (§10.4). Rects are relative
// to anchor, a projected world point, so they stay within int16 however large the map is.
// The light of the translucent pass (§9.9): the scene light of pass 3 and its point and spot
// lights, read from the uniform buffer pass 3 filled (GBuffer::lightBuffer). lit = false gives
// neutral light, as an unlit environment does.
struct TranslucentLight {
    bool lit = false;
    SceneLight scene{};
    std::uint32_t lightBuffer = 0; // GL buffer name; 0 leaves binding 0 as it is
    std::size_t lightCount = 0;
};

// The reflection pass (§11, M8.5): the G-buffer's albedo (whose alpha holds the material id) and
// depth, and Environment's reflection and ripple settings. waterColor is linear; ripple is the
// amplitude in pixels, the rows per wave and the phase in turns.
struct ReflectionDesc {
    const gfx::Texture* albedo = nullptr;
    const gfx::Texture* depthTexture = nullptr;
    float strength = 0.6f;
    float fade = 0.6f;
    float depth = 32.0f; // world units below the foot the water may lie
    float tint = 0.3f;
    glm::vec3 waterColor{0.0f};
    glm::vec3 ripple{0.0f, 7.0f, 0.0f};
};

struct StaticQuads {
    gfx::Buffer buffer;
    gfx::VertexArray vao;
    std::size_t count = 0;
    glm::ivec2 anchor{0, 0};
};

class QuadBatcher {
public:
    // Builds the program and vertex array. Needs a current GL 3.3 context. Returns nullptr and
    // puts the reason into *error on failure.
    static std::unique_ptr<QuadBatcher> create(std::string* error);

    // Hot reload (§9.4, §13.3, roadmap M4.7): rebuilds the programs with sources from
    // `override` where it has them (by root-relative path, such as "render/quad.frag" or
    // "core/projection.glsl") and the built-in sources elsewhere. On a compile or link error
    // the current programs stay and *error has the log.
    bool reloadShaders(const gfx::ShaderLoader& override, std::string* error);
    // The shader files the programs were last built from.
    const std::vector<std::string>& shaderFiles() const { return shaderFiles_; }
    // A built-in shader source by path, or nullopt (for writing out a copy to edit).
    static std::optional<std::string> builtinShader(std::string_view path);

    // Draws list into the bound framebuffer (view.target in size): the opaque layer with depth
    // test GL_LEQUAL and depth writes, then the overlay layer with the test but no writes.
    // textures[i] is the texture array for QuadBatch::texture == i; batches whose texture is
    // missing or empty are skipped. Texels with alpha 0 are discarded (binary alpha, §9.2);
    // every other texel is multiplied by the instance tint (identity tint: copied exactly) and
    // writes the depth of its quad's nearness plane at the pixel centre. A framebuffer without
    // a depth attachment passes every test, giving painter's order.
    // materials[i] and emissive[i] are the material arrays parallel to textures[i] (§9.4).
    // Materials give each texel's normal map (into the G-buffer's N, §9.6; texels without one
    // get the surface's analytic normal) and, for quads with kFlagDepthOffset, its depth offset:
    // the depth-offset variant adds 2Δ to the texel's nearness (§4.6). Emissive gives E and the
    // specular strength in N's alpha.
    void draw(const RenderList& list, std::span<const gfx::TextureArray* const> textures,
              const QuadView& view, std::span<const gfx::TextureArray* const> materials = {},
              std::span<const gfx::TextureArray* const> emissive = {});

    // Draws the translucent layer of the list that the last draw() uploaded (§9.9), far to near
    // as extraction sorted it, into the bound framebuffer: the composited colour C with the
    // opaque depth attached. Each texel's colour, decoded to linear, is multiplied by its
    // instance's light (computed once per instance at its centre) plus its emissive, and blended
    // premultiplied by the texel alpha × tint alpha; texels with alpha 0 are discarded. Depth is
    // tested (GL_LEQUAL) but not written. Does nothing when the list's translucent layer is not
    // the one the last draw() uploaded.
    void drawTranslucent(const RenderList& list, std::span<const gfx::TextureArray* const> textures,
                         const QuadView& view, const TranslucentLight& light,
                         std::span<const gfx::TextureArray* const> emissive = {});

    // Draws the reflection layer of the list that the last draw() uploaded (M8.5) into the bound
    // framebuffer (C): each quad is a reflective sprite mirrored about the water found under it
    // per pixel, drawn only on water texels, lit at the sprite's foot, tinted toward the water,
    // fading with distance from the foot and blended premultiplied. No depth test or writes.
    void drawReflections(const RenderList& list, std::span<const gfx::TextureArray* const> textures,
                         const QuadView& view, const TranslucentLight& light,
                         const ReflectionDesc& desc);

    // Uploads quads into a new static buffer; rects are relative to anchor.
    StaticQuads createStatic(std::span<const QuadInstance> quads, glm::ivec2 anchor,
                             std::string_view label);
    // Draws static quads into the bound framebuffer with the opaque layer's depth state, in one
    // instanced draw that reads pages. Not counted in stats().
    void drawStatic(const StaticQuads& quads, const gfx::TextureArray& pages, const QuadView& view,
                    const gfx::TextureArray* materials = nullptr,
                    const gfx::TextureArray* emissive = nullptr);

    const QuadBatcherStats& stats() const { return stats_; }

private:
    QuadBatcher() = default;
    void reserve(std::size_t instances);
    void pointAttributes(std::size_t firstInstance);
    void setView(const QuadView& view);
    // Binds the material arrays that exist to units 1 and 2 and tells the program which.
    static void bindMaps(const gfx::Program& program, const gfx::TextureArray* materials,
                         const gfx::TextureArray* emissive);

    void drawLayer(const RenderList& list, Layer layer, std::size_t base,
                   std::span<const gfx::TextureArray* const> textures,
                   std::span<const gfx::TextureArray* const> materials,
                   std::span<const gfx::TextureArray* const> emissive, const gfx::Program* only);

    gfx::Program programs_[kPipelineCount]; // by QuadPipeline
    gfx::Program translucent_;
    gfx::Program reflection_;
    std::size_t translucentBase_ = 0; // first translucent instance in the buffer
    std::size_t reflectionBase_ = 0;
    std::size_t reflectionCount_ = 0;
    std::size_t translucentCount_ = 0; // translucent instances the last draw() uploaded
    std::vector<std::string> shaderFiles_;
    gfx::Buffer instances_; // persistent, grow-only (§9.2)
    gfx::VertexArray vao_;
    std::size_t attributeBase_ = 0; // first instance the attribute pointers start at
    QuadBatcherStats stats_;
};

} // namespace obskur::render
