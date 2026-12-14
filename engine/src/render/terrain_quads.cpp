#include "render/terrain_quads.hpp"

namespace obskur::render {

SurfaceKind surfaceKindOf(world::TerrainSurface surface) {
    switch (surface) {
    case world::TerrainSurface::SouthFace:
    case world::TerrainSurface::EastFace:
        return SurfaceKind::Upright;
    case world::TerrainSurface::Slope:
        return SurfaceKind::Plane;
    case world::TerrainSurface::Top:
        break;
    }
    return SurfaceKind::Flat;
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

void pickTerrain(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                 glm::ivec2 pixel, const TexelOpaque& opaque, std::optional<TerrainPick>& best) {
    if (pixel.x < geometry.boundsMin.x || pixel.y < geometry.boundsMin.y ||
        pixel.x >= geometry.boundsMax.x || pixel.y >= geometry.boundsMax.y) {
        return;
    }
    const glm::vec2 centre = glm::vec2(pixel) + 0.5f;
    for (const world::TerrainQuad& t : geometry.quads) {
        const glm::ivec2 local = pixel - t.pos;
        if (local.x < 0 || local.y < 0 || local.x >= t.size.x || local.y >= t.size.y) continue;
        if (t.tile >= tiles.size()) continue;
        const AtlasRegion& region = tiles[t.tile];
        if (region.size.x <= 0 || region.size.y <= 0) continue;
        // The texel the quad shows there: its tile's, repeated when the quad is larger.
        if (!opaque(region.page, region.pos + local % region.size)) continue;
        QuadInstance q{};
        setNearness(q, t.plane, surfaceKindOf(t.surface));
        const float n = nearnessPlane(q).at(centre);
        if (best && n < best->nearness) continue;
        best = TerrainPick{
            .quad = t, .nearness = n, .world = worldFromNearness(centre, t.plane.at(centre))};
    }
}

} // namespace obskur::render
