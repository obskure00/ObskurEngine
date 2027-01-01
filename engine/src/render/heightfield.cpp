#include "render/heightfield.hpp"

#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"
#include "sim/world/terrain_walls.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/common.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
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
    // Terrain columns: the whole-map texture, shifted to the heightfield's origin.
    {"render/heightfield_terrain.frag", R"(
uniform sampler2D uTerrain;
uniform ivec2 uOffset; // heightfield texel (0, 0) in terrain texels
layout(location = 0) out vec4 oSpan;
void main() {
    ivec2 t = ivec2(gl_FragCoord.xy) + uOffset;
    ivec2 size = textureSize(uTerrain, 0);
    if (t.x < 0 || t.y < 0 || t.x >= size.x || t.y >= size.y) {
        oSpan = vec4(-1000.0, -1000.0, 0.0, 1.0);
        return;
    }
    oSpan = vec4(texelFetch(uTerrain, t, 0).rg, 0.0, 1.0);
}
)"},
    // Occluder footprints: one quad per stamp in heightfield texels.
    {"render/heightfield_stamp.vert", R"(
layout(std140) uniform Stamps {
    vec4 uStamps[512]; // per stamp: centre, half extents (texels); bottom, top, circle
};
uniform int uSize;
flat out int vStamp;
out vec2 vLocal; // −1 … 1 across the footprint
void main() {
    vec4 a = uStamps[gl_InstanceID * 2];
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    // One texel of margin so a small disc still covers the texel centres it contains.
    vec2 halfSize = a.zw + 1.0;
    vec2 p = a.xy + corner * halfSize;
    gl_Position = vec4(p / float(uSize) * 2.0 - 1.0, 0.0, 1.0);
    vLocal = corner * halfSize / max(a.zw, vec2(1e-3));
    vStamp = gl_InstanceID;
}
)"},
    {"render/heightfield_stamp.frag", R"(
layout(std140) uniform Stamps {
    vec4 uStamps[512];
};
flat in int vStamp;
in vec2 vLocal;
layout(location = 0) out vec4 oSpan;
void main() {
    vec4 b = uStamps[vStamp * 2 + 1];
    if (b.z > 0.5 ? dot(vLocal, vLocal) > 1.0 : max(abs(vLocal.x), abs(vLocal.y)) > 1.0) discard;
    oSpan = vec4(b.y, -b.x, 0.0, 1.0);
}
)"},
};

std::optional<std::string> builtin(std::string_view path) {
    const auto it = kShaders.find(path);
    if (it == kShaders.end()) return std::nullopt;
    return std::string(it->second);
}

std::optional<gfx::Program> build(std::string_view vert, std::string_view frag,
                                  std::string_view label, std::string* error) {
    const gfx::ShaderLoader load = [](std::string_view path) { return builtin(path); };
    auto vs = gfx::preprocessShader(vert, load, {.stage = gfx::ShaderStage::Vertex, .defines = {}});
    auto fs =
        gfx::preprocessShader(frag, load, {.stage = gfx::ShaderStage::Fragment, .defines = {}});
    if (!vs.ok() || !fs.ok()) {
        *error = vs.ok() ? fs.error : vs.error;
        return std::nullopt;
    }
    return gfx::Program::build(label, *vs.shader, *fs.shader, error);
}

glm::vec2 columnAt(const world::TileMap& map, glm::vec2 xy) {
    const auto top = world::groundZ(map, xy, 1.0e6f);
    if (!top) return {kHeightfieldEmpty, kHeightfieldEmpty};
    return {*top, -kHeightfieldEmpty}; // solid down to far below the map
}

} // namespace

TerrainHeights rasterizeTerrain(const world::TileMap& map) {
    TerrainHeights h;
    const glm::vec2 extent = glm::vec2(map.size() * map.tileSize());
    h.size = glm::ivec2(glm::ceil(extent / kHeightfieldTexel));
    h.texels.assign(static_cast<std::size_t>(h.size.x) * static_cast<std::size_t>(h.size.y),
                    glm::vec2(kHeightfieldEmpty));
    rasterizeTerrainCells(map, {0, 0}, map.size() - 1, h);
    return h;
}

glm::ivec4 rasterizeTerrainCells(const world::TileMap& map, glm::ivec2 lo, glm::ivec2 hi,
                                 TerrainHeights& heights) {
    lo = glm::clamp(lo, glm::ivec2(0), map.size() - 1);
    hi = glm::clamp(hi, lo, map.size() - 1);
    const float t = static_cast<float>(map.tileSize());
    const glm::ivec2 a = glm::clamp(glm::ivec2(glm::floor(glm::vec2(lo) * t / kHeightfieldTexel)),
                                    glm::ivec2(0), heights.size);
    const glm::ivec2 b = glm::clamp(
        glm::ivec2(glm::ceil(glm::vec2(hi + 1) * t / kHeightfieldTexel)), a, heights.size);
    // At high art densities one flat cell can span thousands of shadow texels.
    // Sample its full stack once. Non-aligned grids and slopes keep the exact
    // per-texel ground query, including the last partial cell of an odd grid.
    const int span = std::fmod(t, kHeightfieldTexel) == 0 ? int(t / kHeightfieldTexel) : 1;
    for (int y = a.y; y < b.y; y += span) {
        for (int x = a.x; x < b.x; x += span) {
            bool flat = span > 1;
            for (int f = 0; flat && f < map.floorCount(); ++f) {
                flat = map.shape({x / span, y / span}, f) == world::CellShape::Full;
            }
            const auto sample = [&](int px, int py) {
                return columnAt(map, (glm::vec2(px, py) + 0.5f) * kHeightfieldTexel);
            };
            const auto first = sample(x, y);
            const int width = std::min(span, b.x - x);
            for (int row = y; row < std::min(y + span, b.y); ++row) {
                auto* dst =
                    heights.texels.data() + std::size_t(row) * std::size_t(heights.size.x) + x;
                if (flat || span == 1) {
                    std::fill_n(dst, width, first);
                } else {
                    for (int i = 0; i < width; ++i) dst[i] = sample(x + i, row);
                }
            }
        }
    }
    return {a, b - a};
}

std::unique_ptr<Heightfield> Heightfield::create(std::string* error) {
    auto terrain = build("render/fullscreen.vert", "render/heightfield_terrain.frag",
                         "heightfield terrain", error);
    if (!terrain) return nullptr;
    auto stamp = build("render/heightfield_stamp.vert", "render/heightfield_stamp.frag",
                       "heightfield stamps", error);
    if (!stamp) return nullptr;
    auto h = std::unique_ptr<Heightfield>(new Heightfield());
    h->terrainProgram_ = std::move(*terrain);
    h->terrainProgram_.setSampler("uTerrain", 0);
    h->stampProgram_ = std::move(*stamp);
    h->stampProgram_.setUniformBlock("Stamps", 4);
    h->stampProgram_.setInt("uSize", kHeightfieldSize);
    h->stampBuffer_ = gfx::Buffer::create(kMaxOccluders * 2 * sizeof(glm::vec4), nullptr,
                                          gfx::BufferUsage::Stream, "occluder stamps");
    h->texture_ = gfx::Texture::create2D({.size = {kHeightfieldSize, kHeightfieldSize},
                                          .format = gfx::TextureFormat::RG16F,
                                          .label = "shadow heightfield",
                                          .group = gfx::TextureGroup::Shadows});
    h->target_ = gfx::Framebuffer::create("shadow heightfield");
    h->target_.attachColor(0, h->texture_);
    h->empty_ = gfx::VertexArray::create("heightfield");
    return h;
}

void Heightfield::setTerrain(const world::TileMap& map) {
    heights_ = rasterizeTerrain(map);
    cellsRasterised_ +=
        static_cast<std::size_t>(map.size().x) * static_cast<std::size_t>(map.size().y);
    terrain_ = {};
    if (heights_.size.x <= 0 || heights_.size.y <= 0) return;
    terrain_ = gfx::Texture::create2D({.size = heights_.size,
                                       .format = gfx::TextureFormat::RG16F,
                                       .label = "terrain heights",
                                       .group = gfx::TextureGroup::Shadows},
                                      heights_.texels.data());
}

void Heightfield::terrainChanged(const world::TileMap& map, glm::ivec2 cell) {
    if (!terrain_ || heights_.size != glm::ivec2(glm::ceil(glm::vec2(map.size() * map.tileSize()) /
                                                           kHeightfieldTexel))) {
        setTerrain(map);
        return;
    }
    const glm::ivec4 r = rasterizeTerrainCells(map, cell - 1, cell + 1, heights_);
    cellsRasterised_ += 9;
    if (r.z <= 0 || r.w <= 0) return;
    std::vector<glm::vec2> region;
    region.reserve(static_cast<std::size_t>(r.z) * static_cast<std::size_t>(r.w));
    for (int y = r.y; y < r.y + r.w; ++y) {
        for (int x = r.x; x < r.x + r.z; ++x) region.push_back(heights_.at(x, y));
    }
    terrain_.upload({r.x, r.y}, {r.z, r.w}, region.data());
}

void Heightfield::update(glm::vec2 centre, std::span<const OccluderStamp> occluders) {
    const gfx::DebugGroup group("heightfield");
    const glm::vec2 snapped = glm::floor(centre / kHeightfieldTexel) * kHeightfieldTexel;
    origin_ = snapped - float(kHeightfieldSize / 2) * kHeightfieldTexel;
    target_.bind();
    gfx::setViewport({kHeightfieldSize, kHeightfieldSize});
    gfx::state::setScissor(std::nullopt);
    gfx::state::setDepthTest(false);
    gfx::state::setBlend(gfx::BlendMode::Off);
    if (terrain_) {
        terrainProgram_.setIVec2("uOffset", glm::ivec2(glm::round(origin_ / kHeightfieldTexel)));
        terrainProgram_.bind();
        terrain_.bind(0);
        gfx::draw(empty_, gfx::Primitive::Triangles, 0, 3);
    } else {
        gfx::clearBuffer(0, glm::vec4(kHeightfieldEmpty, kHeightfieldEmpty, 0.0f, 1.0f));
    }
    const std::size_t count = std::min(occluders.size(), kMaxOccluders);
    if (count == 0) return;
    std::vector<glm::vec4> data;
    data.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        const OccluderStamp& o = occluders[i];
        data.emplace_back((o.centre - origin_) / kHeightfieldTexel,
                          o.halfExtents / kHeightfieldTexel);
        data.emplace_back(o.bottom, o.top, o.circle ? 1.0f : 0.0f, 0.0f);
    }
    stampBuffer_.upload(0, data.data(), data.size() * sizeof(glm::vec4));
    gfx::state::bindUniformBuffer(4, stampBuffer_.id());
    gfx::state::setBlend(gfx::BlendMode::Max);
    stampProgram_.bind();
    gfx::draw(empty_, gfx::Primitive::TriangleStrip, 0, 4, static_cast<int>(count));
    gfx::state::setBlend(gfx::BlendMode::Off);
}

} // namespace obskur::render
