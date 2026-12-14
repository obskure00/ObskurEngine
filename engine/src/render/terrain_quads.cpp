#include "render/terrain_quads.hpp"

namespace obskur::render {

SurfaceKind surfaceKindOf(world::TerrainSurface surface) {
    return surface == world::TerrainSurface::Face ? SurfaceKind::Upright : SurfaceKind::Flat;
}

void appendTerrainQuads(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                        glm::ivec2 anchor, std::vector<QuadInstance>& out) {
    for (const world::TerrainQuad& t : geometry.quads) {
        if (t.tile >= tiles.size()) continue;
        AtlasRegion region = tiles[t.tile];
        if (region.size.x <= 0 || region.size.y <= 0) continue;
        // The quad shows the tile one texel per pixel; a tile larger than the quad shows its
        // top-left part, a smaller one repeats.
        QuadInstance q = makeSpriteQuad(t.pos - anchor, region);
        q.rect[2] = static_cast<std::int16_t>(t.size.x);
        q.rect[3] = static_cast<std::int16_t>(t.size.y);
        setNearness(q, t.plane, surfaceKindOf(t.surface));
        out.push_back(q);
    }
}

} // namespace obskur::render
