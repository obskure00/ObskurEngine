#pragma once

// Atlas pages (ARCHITECTURE.md §9.4, roadmap M1.3): images packed by AtlasPacker into the layers
// of one GL_TEXTURE_2D_ARRAY of 2048×2048 RGBA8 pages, sampled with GL_NEAREST only. Each region
// is uploaded with a 1 px extrusion of its edge texels. Every page also has a CPU alpha bitmask
// for picking (§9.12), so hit tests never read the GPU back.

#include "gfx/texture.hpp"
#include "render/atlas_packer.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace obskur::render {

struct AtlasDesc {
    int pageSize = kAtlasPageSize; // tests use small pages to cover several layers cheaply
    std::string label = "atlas albedo";
};

class Atlas {
public:
    // No GL work happens until the first image is added, so an unused atlas costs nothing.
    explicit Atlas(AtlasDesc desc = {});

    // Packs, extrudes and uploads one image, and records its alpha. nullopt when the image is
    // empty, larger than a page allows, or the texture array has no layers left.
    std::optional<AtlasRegion> add(const assets::Image& image);

    // Adds many images at once, which packs tighter than adding them one by one. Results are in
    // input order.
    std::vector<std::optional<AtlasRegion>> add(std::span<const assets::Image> images);

    // Hot reload (§9.4): puts a new image into an existing region when it fits the region's
    // capacity. The rest of the region's slot is cleared to transparent. Returns the updated
    // region, or nullopt when the image does not fit (the caller adds it as a new region).
    std::optional<AtlasRegion> replace(const AtlasRegion& region, const assets::Image& image);

    // Picking (§9.12): whether the atlas texel on `page` is opaque, from the CPU bitmask.
    bool opaqueAt(int page, glm::ivec2 texel) const;
    const AlphaMask& alphaMask(int page) const { return masks_[static_cast<std::size_t>(page)]; }

    // The texture array; empty until the first image is added.
    const gfx::TextureArray& texture() const { return texture_; }
    int pageCount() const { return packer_.pageCount(); }
    int pageSize() const { return packer_.pageSize(); }
    std::size_t regionCount() const { return regions_; }
    AtlasStats stats() const;

private:
    // Makes sure the texture array and the masks cover every page the packer opened. Returns false
    // when the array cannot grow that far.
    bool ensurePages();
    void write(const AtlasRegion& region, const assets::Image& image);

    AtlasDesc desc_;
    AtlasPacker packer_;
    gfx::TextureArray texture_;
    std::vector<AlphaMask> masks_;
    std::size_t regions_ = 0;
};

} // namespace obskur::render
