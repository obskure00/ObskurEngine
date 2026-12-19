#pragma once

// Terrain geometry to render quads (ARCHITECTURE.md §10.2, §10.4, roadmap M2.3). GL-free, so the
// headless unit tests cover it; render/terrain.hpp uploads the result into per-chunk static
// instance buffers.

#include "render/atlas_packer.hpp"
#include "render/quad.hpp"
#include "sim/world/terrain_geometry.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace obskur::render {

// The render surface kind of a generated quad: tops are flat, cliff faces upright, ramps and
// stairs general planes.
SurfaceKind surfaceKindOf(world::TerrainSurface surface);

// Appends one QuadInstance per quad of geometry whose tile has a region in tiles (indexed by
// TileId), with its rect relative to anchor (a projected world point) and its nearness plane,
// ε included for faces. Quads whose tile has no region are skipped.
void appendTerrainQuads(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                        glm::ivec2 anchor, std::vector<QuadInstance>& out);

// What a projected pixel shows of the terrain (§9.12 picking): the quad that wins the depth
// test there, its nearness (ε included for faces, as the depth test sees it) and the surface
// point at the pixel centre.
struct TerrainPick {
    world::TerrainQuad quad;
    float nearness = 0.0f;
    glm::vec3 world{0.0f, 0.0f, 0.0f};
};

// Whether the atlas texel `texel` on `page` is opaque (Atlas::opaqueAt).
using TexelOpaque = std::function<bool(int page, glm::ivec2 texel)>;

// Tests geometry's quads at projected pixel `pixel` and keeps in best the nearest one whose
// tile texel there is opaque. Later quads win ties, as in drawing (GL_LEQUAL); call it for the
// chunks in draw order.
void pickTerrain(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                 glm::ivec2 pixel, const TexelOpaque& opaque, std::optional<TerrainPick>& best,
                 int floor = -1);

} // namespace obskur::render
