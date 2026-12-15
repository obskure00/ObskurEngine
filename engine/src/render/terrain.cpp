#include "render/terrain.hpp"

#include "render/atlas.hpp"
#include "render/terrain_quads.hpp"

#include <glm/common.hpp>

#include <format>
#include <utility>

namespace obskur::render {

void Terrain::set(QuadBatcher& batcher, world::TileMap map, world::TerrainStyle style,
                  std::vector<AtlasRegion> tiles) {
    map_ = std::move(map);
    style_ = std::move(style);
    tiles_ = std::move(tiles);
    const glm::ivec2 count = map_->chunkCount();
    chunks_.clear();
    chunks_.resize(static_cast<std::size_t>(count.x) * static_cast<std::size_t>(count.y));
    for (int cy = 0; cy < count.y; ++cy) {
        for (int cx = 0; cx < count.x; ++cx) rebuild(batcher, {cx, cy});
    }
}

void Terrain::clear() {
    map_.reset();
    chunks_.clear();
    stats_ = {};
}

std::size_t Terrain::chunkIndex(glm::ivec2 chunk) const {
    return static_cast<std::size_t>(chunk.y) * static_cast<std::size_t>(map_->chunkCount().x) +
           static_cast<std::size_t>(chunk.x);
}

void Terrain::rebuild(QuadBatcher& batcher, glm::ivec2 chunk) {
    if (!map_) return;
    const glm::ivec2 count = map_->chunkCount();
    if (chunk.x < 0 || chunk.y < 0 || chunk.x >= count.x || chunk.y >= count.y) return;
    Chunk& c = chunks_[chunkIndex(chunk)];
    c.geometry = world::buildChunkGeometry(*map_, chunk, style_);
    scratch_.clear();
    appendTerrainQuads(c.geometry, tiles_, c.geometry.boundsMin, scratch_);
    c.quads = batcher.createStatic(scratch_, c.geometry.boundsMin,
                                   std::format("terrain chunk {},{}", chunk.x, chunk.y));
    ++stats_.rebuilds;
    stats_.chunks = 0;
    stats_.quads = 0;
    for (const Chunk& other : chunks_) {
        if (other.quads.count == 0) continue;
        ++stats_.chunks;
        stats_.quads += other.quads.count;
    }
}

void Terrain::rebuildAround(QuadBatcher& batcher, glm::ivec2 cell) {
    if (!map_) return;
    // A cell's level decides its own top and faces, the south face of its north neighbour and
    // the east face of its west neighbour (which fall to it), and the edge tiles of the faces
    // beside it: its west and east neighbours' south faces, its north and south neighbours' east
    // faces.
    glm::ivec2 done[5];
    int n = 0;
    for (glm::ivec2 c : {cell, cell - glm::ivec2(0, 1), cell + glm::ivec2(0, 1),
                         cell - glm::ivec2(1, 0), cell + glm::ivec2(1, 0)}) {
        const glm::ivec2 chunk = map_->chunkOf(glm::clamp(c, glm::ivec2(0), map_->size() - 1));
        bool seen = false;
        for (int i = 0; i < n; ++i) seen = seen || done[i] == chunk;
        if (seen) continue;
        done[n++] = chunk;
        rebuild(batcher, chunk);
    }
}

std::optional<TerrainPick> Terrain::pick(glm::ivec2 pixel, const Atlas& atlas) const {
    std::optional<TerrainPick> best;
    const TexelOpaque opaque = [&](int page, glm::ivec2 texel) {
        return atlas.opaqueAt(page, texel);
    };
    for (const Chunk& c : chunks_) {
        if (c.quads.count == 0) continue;
        pickTerrain(c.geometry, tiles_, pixel, opaque, best);
    }
    return best;
}

const world::ChunkGeometry* Terrain::geometry(glm::ivec2 chunk) const {
    if (!map_) return nullptr;
    const glm::ivec2 count = map_->chunkCount();
    if (chunk.x < 0 || chunk.y < 0 || chunk.x >= count.x || chunk.y >= count.y) return nullptr;
    return &chunks_[chunkIndex(chunk)].geometry;
}

void Terrain::draw(QuadBatcher& batcher, const gfx::TextureArray& pages, const QuadView& view,
                   const gfx::TextureArray* materials, const gfx::TextureArray* emissive) {
    stats_.drawnChunks = 0;
    stats_.drawnQuads = 0;
    for (const Chunk& c : chunks_) {
        if (c.quads.count == 0) continue;
        const glm::ivec2 min = c.geometry.boundsMin - view.origin;
        const glm::ivec2 max = c.geometry.boundsMax - view.origin;
        if (max.x <= 0 || max.y <= 0 || min.x >= view.target.x || min.y >= view.target.y) {
            continue;
        }
        batcher.drawStatic(c.quads, pages, view, materials, emissive);
        ++stats_.drawnChunks;
        stats_.drawnQuads += c.quads.count;
    }
}

} // namespace obskur::render
