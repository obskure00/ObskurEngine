#pragma once

// Terrain rendering (ARCHITECTURE.md §10.2, §10.4, roadmap M2.3): a TileMap's chunks, each built
// once into a static instance buffer and rebuilt only when the map changes. Chunks outside the
// view are culled; each visible chunk is one instanced draw.

#include "render/atlas_packer.hpp"
#include "render/quad_batcher.hpp"
#include "render/terrain_quads.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/vec2.hpp>

#include <cstddef>
#include <optional>
#include <vector>

namespace obskur::render {

class Atlas;

struct TerrainStats {
    std::size_t chunks = 0;      // chunks with geometry
    std::size_t drawnChunks = 0; // of those, drawn by the last draw()
    std::size_t quads = 0;       // quads in all chunks
    std::size_t drawnQuads = 0;  // quads drawn by the last draw()
    std::uint64_t rebuilds = 0;  // chunk builds since start
};

class Terrain {
public:
    // Replaces the map and builds every chunk. tiles maps TileId to atlas regions.
    void set(QuadBatcher& batcher, world::TileMap map, world::TerrainStyle style,
             std::vector<AtlasRegion> tiles);
    void clear();
    bool empty() const { return !map_.has_value(); }

    // The map, for edits; call rebuild for each chunk an edit touched (a cell's chunk, and the
    // chunks of its four neighbours, whose faces and edges read it).
    world::TileMap* map() { return map_ ? &*map_ : nullptr; }
    const world::TileMap* map() const { return map_ ? &*map_ : nullptr; }
    void rebuild(QuadBatcher& batcher, glm::ivec2 chunk);
    // Rebuilds the chunks whose geometry can depend on a cell: its own, and those of its cardinal
    // neighbours, plus diagonals for terrain transitions.
    void rebuildAround(QuadBatcher& batcher, glm::ivec2 cell);

    // Draws every chunk that overlaps the view, before the sprites (opaque layer).
    // materials and emissive are the atlas's parallel arrays, when it has them (§9.4).
    void draw(QuadBatcher& batcher, const gfx::TextureArray& pages, const QuadView& view,
              const gfx::TextureArray* materials = nullptr,
              const gfx::TextureArray* emissive = nullptr);

    const TerrainStats& stats() const { return stats_; }
    // What the terrain shows at projected pixel `pixel` (§9.12 picking), by the tiles' alpha in
    // the atlas; nothing over the sky.
    std::optional<TerrainPick> pick(glm::ivec2 pixel, const Atlas& atlas, int floor = -1) const;
    // The last built geometry of a chunk, for tests and the overlay.
    const world::ChunkGeometry* geometry(glm::ivec2 chunk) const;

private:
    struct Chunk {
        world::ChunkGeometry geometry;
        StaticQuads quads;
    };
    std::size_t chunkIndex(glm::ivec2 chunk) const;

    std::optional<world::TileMap> map_;
    world::TerrainStyle style_;
    std::vector<AtlasRegion> tiles_;
    std::vector<Chunk> chunks_;
    std::vector<QuadInstance> scratch_;
    TerrainStats stats_;
};

} // namespace obskur::render
