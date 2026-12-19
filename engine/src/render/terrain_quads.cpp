#include "render/terrain_quads.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::render {

SurfaceKind surfaceKindOf(world::TerrainSurface surface) {
    switch (surface) {
    case world::TerrainSurface::SouthFace:
    case world::TerrainSurface::EastFace:
    case world::TerrainSurface::Billboard:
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
        // An animated tile's region holds its frames side by side; the quad shows one of them
        // (the shader steps through the rest, §10.4).
        if (t.animFrames > 1) region.size.x /= t.animFrames;
        // The quad shows the tile one texel per pixel; a tile larger than the quad shows its
        // top-left part, a smaller one repeats.
        QuadInstance q = makeSpriteQuad(t.pos - anchor, region, t.flipX ? FlipX : FlipNone);
        q.rect[2] = static_cast<std::int16_t>(t.size.x);
        q.rect[3] = static_cast<std::int16_t>(t.size.y);
        q.animFrames = t.animFrames;
        q.animMs = t.animMs;
        setNearness(q, t.plane, surfaceKindOf(t.surface));
        if (t.water) q.flags |= kFlagWater;
        if (t.reveal) q.flags |= kFlagReveal;
        q.palette = paletteBits(t.cycle, 0);
        if ((t.sway != 0.0f || t.bend > 0.0f) && t.size == region.size) {
            // Ground cover (M8.3): padded for the most it can lean, a strong gust (4 units of
            // swayAt) plus a full bend; the shader drops what would fall further.
            const std::uint32_t bits = swayBits(t.sway) | bendBits(t.bend);
            const int pad = std::min(
                static_cast<int>(std::ceil(std::abs(swayLean(bits)) * 4.0f + bendOf(bits))), 32);
            q.flags |= kFlagWindSway | bits;
            q.rect[0] = static_cast<std::int16_t>(q.rect[0] - pad);
            q.rect[2] = static_cast<std::int16_t>(q.rect[2] + 2 * pad);
        }
        out.push_back(q);
    }
}

void pickTerrain(const world::ChunkGeometry& geometry, std::span<const AtlasRegion> tiles,
                 glm::ivec2 pixel, const TexelOpaque& opaque, std::optional<TerrainPick>& best,
                 int floor) {
    if (pixel.x < geometry.boundsMin.x || pixel.y < geometry.boundsMin.y ||
        pixel.x >= geometry.boundsMax.x || pixel.y >= geometry.boundsMax.y) {
        return;
    }
    const glm::vec2 centre = glm::vec2(pixel) + 0.5f;
    for (const world::TerrainQuad& t : geometry.quads) {
        if (floor != -1 && t.floor != floor) continue;
        const glm::ivec2 local = pixel - t.pos;
        if (local.x < 0 || local.y < 0 || local.x >= t.size.x || local.y >= t.size.y) continue;
        if (t.tile >= tiles.size()) continue;
        AtlasRegion region = tiles[t.tile];
        if (region.size.x <= 0 || region.size.y <= 0) continue;
        if (t.animFrames > 1) region.size.x /= t.animFrames; // the first frame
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
