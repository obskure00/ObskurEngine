#pragma once

// The shadow heightfield (ARCHITECTURE.md §9.8, roadmap M6.3): a world-space, top-down RG16F
// map around the camera. Each texel holds one occupied z-span: R = the highest occluder top,
// G = −(the lowest occluder bottom), so a single GL_MAX blend keeps the union of everything
// stamped into it. A texel with R < G·(−1), such as the cleared (−1000, −1000), is empty.
//
// Terrain columns come from a whole-map texture that the CPU rasterises once and again only
// around a changed cell; Occluder footprints (trunks, canopies, walls of props) are stamped
// each frame. One span per texel means overhangs are approximated: a bridge deck reads as a
// solid column (§23).

#include "gfx/buffer.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"

#include <glm/vec2.hpp>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace obskur::world {
class TileMap;
}

namespace obskur::render {

inline constexpr int kHeightfieldSize = 256;      // texels per side
inline constexpr float kHeightfieldTexel = 2.0f;  // world units per texel
inline constexpr float kHeightfieldEmpty = -1000.0f;
inline constexpr std::size_t kMaxOccluders = 256;

// A footprint stamped into the heightfield: a disc (radius in halfExtents.x) or an axis-aligned
// box around centre, occupying [bottom, top] in world z.
struct OccluderStamp {
    glm::vec2 centre{0.0f};
    glm::vec2 halfExtents{4.0f};
    bool circle = true;
    float bottom = 0.0f;
    float top = 16.0f;
};

// Terrain heights for the whole map, one texel per kHeightfieldTexel world units from the map's
// corner (0, 0): (top, −bottom) of the column under the texel's centre, empty over holes.
struct TerrainHeights {
    glm::ivec2 size{0, 0};
    std::vector<glm::vec2> texels; // row-major, x fastest
    glm::vec2 at(int x, int y) const {
        return texels[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.x) +
                      static_cast<std::size_t>(x)];
    }
};
TerrainHeights rasterizeTerrain(const world::TileMap& map);
// Re-rasterises the texels of cells [lo, hi] (inclusive) in place; returns the texel rectangle
// it rewrote (x, y, w, h).
glm::ivec4 rasterizeTerrainCells(const world::TileMap& map, glm::ivec2 lo, glm::ivec2 hi,
                                 TerrainHeights& heights);

class Heightfield {
public:
    static std::unique_ptr<Heightfield> create(std::string* error);

    // Rasterises the whole map and uploads it.
    void setTerrain(const world::TileMap& map);
    // Re-rasterises the cell and its neighbours (ramps lean on them) and uploads that region.
    void terrainChanged(const world::TileMap& map, glm::ivec2 cell);
    // Cells rasterised since creation, for tests: whole maps count every cell.
    std::size_t cellsRasterised() const { return cellsRasterised_; }

    // Re-centres the heightfield on `centre` (world xy, snapped to whole texels), then draws the
    // terrain columns and stamps the occluders (at most kMaxOccluders) with GL_MAX.
    void update(glm::vec2 centre, std::span<const OccluderStamp> occluders);

    const gfx::Texture& texture() const { return texture_; }
    // World xy of texel (0, 0)'s corner; texel (i, j) covers origin + [i, i+1) × [j, j+1) · texel.
    glm::vec2 origin() const { return origin_; }

private:
    Heightfield() = default;

    gfx::Texture texture_;
    gfx::Framebuffer target_;
    gfx::Texture terrain_;
    TerrainHeights heights_;
    gfx::Program terrainProgram_;
    gfx::Program stampProgram_;
    gfx::Buffer stampBuffer_;
    gfx::VertexArray empty_;
    glm::vec2 origin_{0.0f};
    std::size_t cellsRasterised_ = 0;
};

} // namespace obskur::render
