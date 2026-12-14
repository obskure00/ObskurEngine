#pragma once

// Terrain geometry to render quads (ARCHITECTURE.md §10.2, §10.4, roadmap M2.3). GL-free, so the
// headless unit tests cover it; render/terrain.hpp uploads the result into per-chunk static
// instance buffers.

#include "render/atlas_packer.hpp"
#include "render/quad.hpp"
#include "sim/world/terrain_geometry.hpp"

#include <glm/vec2.hpp>

#include <span>
#include <vector>

namespace obskur::render {

// The render surface kind of a generated quad: tops are flat, cliff faces upright.
SurfaceKind surfaceKindOf(world::TerrainSurface surface);

// Appends one QuadInstance per quad of geometry whose tile has a region in tiles (indexed by
// TileId), with its rect relative to anchor (a projected world point) and its nearness plane,
// ε included for faces. Quads whose tile has no region are skipped.
void appendTerrainQuads(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                        glm::ivec2 anchor, std::vector<QuadInstance>& out);

} // namespace obskur::render
