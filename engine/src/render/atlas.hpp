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
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace obskur::anim {
struct SpriteSheet;
}
namespace obskur::render {

// A material texel without a normal (RGB 0: the surface's analytic normal, §9.4) and without a
// depth offset.
inline constexpr glm::u8vec4 kNeutralMaterial{0, 0, 0, 128};

// A material image (for Atlas::setMaterial) from a normal map: its RGB where it is opaque, the
// analytic normal (RGB 0) elsewhere, no depth offset.
assets::Image materialFromNormalMap(const assets::Image& normal);

// The signed depth offset Δ (world pixels, toward the camera) stored in a material texel's alpha.
constexpr int depthOffsetOf(glm::u8vec4 material) {
    return int(material.a) - 128;
}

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

    // Return an owned slot once all its users are gone. Copies (such as draw
    // commands) are borrowed and must not be released. Consumes the owner.
    // A later single-image add may reuse that capacity without moving live UVs.
    void release(AtlasRegion& region);

    // Adds many images at once, which packs tighter than adding them one by one. Results are in
    // input order.
    std::vector<std::optional<AtlasRegion>> add(std::span<const assets::Image> images);

    // Hot reload (§9.4): puts a new image into an existing region when it fits the region's
    // capacity. The rest of the region's slot is cleared to transparent. Returns the updated
    // region, or nullopt when the image does not fit (the caller adds it as a new region).
    std::optional<AtlasRegion> replace(const AtlasRegion& region, const assets::Image& image);

    // The parallel material array (§9.4): same pages and layout, so a sprite's material texels
    // sit at the same uv as its albedo. RGB is the normal (lighting, M5); alpha the signed depth
    // offset Δ = alpha − 128 in world pixels (§4.6). Texels without a material read neutral:
    // normal (0, 0, 1), Δ = 0. setMaterial uploads `material` (the region's size) for a region
    // added earlier; false when it does not match.
    bool setMaterial(const AtlasRegion& region, const assets::Image& material);
    // The material array; empty until the first setMaterial.
    const gfx::TextureArray& materialTexture() const { return material_; }
    // The emissive array (§9.4): RGB emissive, alpha specular strength; texels without an
    // emissive map read 0. setEmissive uploads `emissive` (the region's size) for a region.
    bool setEmissive(const AtlasRegion& region, const assets::Image& emissive);
    // The emissive array; empty until the first setEmissive.
    const gfx::TextureArray& emissiveTexture() const { return emissive_; }

    // Picking (§9.12): whether the atlas texel on `page` is opaque, from the CPU bitmask.
    bool opaqueAt(int page, glm::ivec2 texel) const;
    const AlphaMask& alphaMask(int page) const { return masks_[static_cast<std::size_t>(page)]; }

    // The texture array; empty until the first image is added.
    const gfx::TextureArray& texture() const { return texture_; }
    int pageCount() const { return packer_.pageCount(); }
    int pageSize() const { return packer_.pageSize(); }
    std::size_t regionCount() const { return regions_; }
    AtlasStats stats() const;
    // Upload oversized sheets by frame, reusing matching rectangles on reload.
    bool splitSheet(std::uint32_t id, const anim::SpriteSheet& sheet, std::string& error);
    const SplitSheets& sheets() const { return sheets_; }
    void forgetSheet(std::uint32_t id);

private:
    // Makes sure the texture array and the masks cover every page the packer opened. Returns false
    // when the array cannot grow that far.
    bool ensurePages();
    // Grows the material array to the albedo array's layers, filled with the neutral material.
    void ensureMaterialLayers();
    // The same for the emissive array, filled with 0.
    void ensureEmissiveLayers();
    // Grows `array` to the albedo array's layers, filling new layers with `fill`.
    void ensureLayers(gfx::TextureArray& array, glm::u8vec4 fill, std::string_view suffix);
    void write(const AtlasRegion& region, const assets::Image& image);

    AtlasDesc desc_;
    AtlasPacker packer_;
    gfx::TextureArray texture_;
    gfx::TextureArray material_;
    gfx::TextureArray emissive_;
    std::vector<AlphaMask> masks_;
    std::size_t regions_ = 0;
    std::map<std::pair<int, int>, std::vector<AtlasRegion>> available_;
    SplitSheets sheets_;
    std::size_t rejectedFrames_ = 0;
};

} // namespace obskur::render
