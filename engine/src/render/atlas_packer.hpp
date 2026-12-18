#pragma once

// Atlas page packing (ARCHITECTURE.md §9.4, roadmap M1.3). GL-free: it decides where images go
// on 2048×2048 pages and keeps the per-page CPU alpha bitmask that picking reads (§9.12).
// render::Atlas puts the texels into a GL texture array at the positions chosen here.
//
// Coordinates are atlas texels with the origin at the top-left of a page and y pointing down,
// the same as assets::Image rows. Atlas pages store image row y at texel row y, so a region's
// texel (x, y) is the source image's pixel (x − pos.x, y − pos.y).

#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace obskur::render {

// Page edge in texels (§9.4).
inline constexpr int kAtlasPageSize = 2048;
// Texels of edge extrusion around every region, so nearest sampling at a region's edge (and the
// row shifts of wind sway, §9.13) never reads a neighbour.
inline constexpr int kAtlasPadding = 1;

// A packed image. pos and size cover the image's own texels, inside the padding.
struct AtlasRegion {
    std::uint16_t page = 0;
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};
    // The largest image that can replace this one in place (hot reload, §9.4): the size the
    // region was packed with. Never smaller than size.
    glm::ivec2 capacity{0, 0};

    bool contains(glm::ivec2 texel) const {
        return texel.x >= pos.x && texel.y >= pos.y && texel.x < pos.x + size.x &&
               texel.y < pos.y + size.y;
    }
    friend bool operator==(const AtlasRegion&, const AtlasRegion&) = default;
};

// Large sheets are indexed by the original Aseprite rectangle. Animation, equipment
// and saved games keep using source coordinates, regardless of page placement.
using FrameRect = std::array<int, 4>;
using SheetFrames = std::map<FrameRect, AtlasRegion>;
using SplitSheets = std::map<std::uint32_t, SheetFrames>;
AtlasRegion spriteFrame(std::span<const AtlasRegion> images, const SplitSheets* sheets,
                        std::uint32_t id, glm::ivec2 pos, glm::ivec2 size);

struct AtlasPageStats {
    std::uint64_t reserved = 0; // texels including extrusion and unused reload capacity
    std::uint64_t padding = 0;
    std::size_t regions = 0;
};

// Numbers for the debug overlay (render::Atlas::stats).
struct AtlasStats {
    int pageSize = 0;
    int pages = 0;            // pages in use
    int layers = 0;           // layers allocated in the texture array (≥ pages)
    std::size_t regions = 0;  // images added
    double fill = 0.0;        // used share of the pages in use, padding included, 0..1
    std::uint64_t bytes = 0;  // albedo texture bytes
    std::uint64_t channelBytes = 0; // material and emissive texture bytes
    std::size_t rejectedFrames = 0;
    std::vector<AtlasPageStats> usage{};
};

// One bit per texel: set where alpha is not zero. Sprites have binary alpha (§9.2), so this is
// exactly the set of texels a sprite draws, and picking can test it without a GPU read-back.
class AlphaMask {
public:
    AlphaMask() = default;
    explicit AlphaMask(glm::ivec2 size);

    glm::ivec2 size() const { return size_; }
    // False outside the mask.
    bool test(glm::ivec2 texel) const;
    void set(glm::ivec2 texel, bool opaque);
    // Sets the bits of the rectangle at pos from image's alpha (assets::isOpaque, §9.6).
    void write(glm::ivec2 pos, const assets::Image& image);
    // Clears the bits of a rectangle.
    void clear(glm::ivec2 pos, glm::ivec2 size);
    // Set bits, for tests and the debug overlay.
    std::size_t count() const;

private:
    glm::ivec2 size_{0, 0};
    std::size_t wordsPerRow_ = 0;
    std::vector<std::uint64_t> bits_;
};

// Skyline packing (stb_rect_pack) onto square pages of a fixed size. Every region gets
// kAtlasPadding texels of free space on each side for the extrusion. A request that no existing
// page can take opens a new page; pages are never closed or compacted.
class AtlasPacker {
public:
    explicit AtlasPacker(int pageSize = kAtlasPageSize);
    ~AtlasPacker();
    AtlasPacker(AtlasPacker&&) noexcept;
    AtlasPacker& operator=(AtlasPacker&&) noexcept;

    // The largest image a page holds: pageSize − 2 · padding on each axis.
    int maxImageSize() const { return pageSize_ - 2 * kAtlasPadding; }
    int pageSize() const { return pageSize_; }
    int pageCount() const { return static_cast<int>(pages_.size()); }

    // Packs one image of the given size into the first page with room, opening a page if none
    // has any. nullopt when the size is empty or larger than maxImageSize().
    std::optional<AtlasRegion> pack(glm::ivec2 size);

    // Packs many images at once: the skyline packer sorts them by height, which wastes less space
    // than packing them one by one. Results are in input order; entries that cannot be packed
    // (empty or too large) are nullopt. The same input always gives the same regions.
    std::vector<std::optional<AtlasRegion>> pack(std::span<const glm::ivec2> sizes);

    // Texels covered by regions on a page, padding included.
    std::uint64_t usedArea(int page) const;
    AtlasPageStats usage(int page) const;

private:
    struct Page;
    // Packs the rectangles at `indices` (padded sizes) into one page; packed entries are written
    // to out and removed from indices.
    void packInto(int page, std::span<const glm::ivec2> sizes, std::vector<std::size_t>& indices,
                  std::vector<std::optional<AtlasRegion>>& out);
    bool fits(glm::ivec2 size) const;

    int pageSize_ = kAtlasPageSize;
    std::vector<std::unique_ptr<Page>> pages_;
};

// A copy of image with `padding` texels around it that repeat its edge texels (corners included),
// as uploaded to the atlas at region.pos − padding.
assets::Image extrudeImage(const assets::Image& image, int padding = kAtlasPadding);

} // namespace obskur::render
