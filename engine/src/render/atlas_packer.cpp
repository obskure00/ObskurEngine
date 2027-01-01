#include "render/atlas_packer.hpp"
#include <glm/common.hpp>

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstring>
#include <numeric>
#include <utility>

namespace obskur::render::detail {

// stb_rect_pack sorts with qsort, which is not stable: rectangles of equal size could come out in
// a different order on each C library, so the same input could pack differently on Windows,
// macOS and Linux. This stable sort makes packing depend only on the input.
void stableSort(void* base, std::size_t count, std::size_t size,
                int (*compare)(const void*, const void*)) {
    if (count < 2) return;
    auto* bytes = static_cast<unsigned char*>(base);
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return compare(bytes + a * size, bytes + b * size) < 0;
    });
    std::vector<unsigned char> sorted(count * size);
    for (std::size_t i = 0; i < count; ++i) {
        std::memcpy(sorted.data() + i * size, bytes + order[i] * size, size);
    }
    std::memcpy(bytes, sorted.data(), sorted.size());
}

} // namespace obskur::render::detail

#define STBRP_SORT obskur::render::detail::stableSort
#define STBRP_ASSERT assert
#define STB_RECT_PACK_IMPLEMENTATION
#include <stb_rect_pack.h>

namespace obskur::render {

// --- AlphaMask ---------------------------------------------------------------------------------

AlphaMask::AlphaMask(glm::ivec2 size)
    : size_(std::max(size.x, 0), std::max(size.y, 0)),
      wordsPerRow_((static_cast<std::size_t>(size_.x) + 63) / 64),
      bits_(wordsPerRow_ * static_cast<std::size_t>(size_.y), 0) {}

bool AlphaMask::test(glm::ivec2 t) const {
    if (t.x < 0 || t.y < 0 || t.x >= size_.x || t.y >= size_.y) return false;
    const std::uint64_t word =
        bits_[static_cast<std::size_t>(t.y) * wordsPerRow_ + static_cast<std::size_t>(t.x) / 64];
    return ((word >> (static_cast<unsigned>(t.x) % 64)) & 1u) != 0;
}

void AlphaMask::set(glm::ivec2 t, bool opaque) {
    if (t.x < 0 || t.y < 0 || t.x >= size_.x || t.y >= size_.y) return;
    std::uint64_t& word =
        bits_[static_cast<std::size_t>(t.y) * wordsPerRow_ + static_cast<std::size_t>(t.x) / 64];
    const std::uint64_t bit = std::uint64_t{1} << (static_cast<unsigned>(t.x) % 64);
    word = opaque ? (word | bit) : (word & ~bit);
}

void AlphaMask::write(glm::ivec2 pos, const assets::Image& image) {
    if (image.empty()) return;
    // Emit a row a word at a time. Leave neighbouring slots in the first and last
    // word alone, including after a transparent replacement or a clipped write.
    const int left = std::max(pos.x, 0);
    if (left >= size_.x || pos.x <= -image.width) return;
    const int first = left - pos.x;
    const int width = std::min(size_.x - left, image.width - first);
    for (int y = 0; y < image.height; ++y) {
        const auto row = std::int64_t(pos.y) + y;
        if (row < 0 || row >= size_.y) continue;
        const auto base = std::size_t(y) * std::size_t(image.width) + std::size_t(first);
        const auto* pixels = image.pixels.data() + 4 * base;
        for (int x = 0; x < width;) {
            const auto offset = static_cast<unsigned>(left + x) % 64;
            const int n = std::min(width - x, 64 - int(offset));
            std::uint64_t value = 0;
            for (int i = 0; i < n; ++i) {
                value |= std::uint64_t(pixels[3] >= assets::kAlphaCutoff) << i;
                pixels += 4;
            }
            auto& word = bits_[std::size_t(row) * wordsPerRow_ + std::size_t(left + x) / 64];
            const auto mask = (~std::uint64_t{0} >> (64 - n)) << offset;
            word = (word & ~mask) | (value << offset);
            x += n;
        }
    }
}

void AlphaMask::clear(glm::ivec2 pos, glm::ivec2 size) {
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) set(pos + glm::ivec2(x, y), false);
    }
}

std::size_t AlphaMask::count() const {
    std::size_t n = 0;
    for (std::uint64_t word : bits_) n += static_cast<std::size_t>(std::popcount(word));
    return n;
}

// --- AtlasPacker -------------------------------------------------------------------------------

struct AtlasPacker::Page {
    stbrp_context context{};
    std::vector<stbrp_node> nodes;
    AtlasPageStats stats;

    explicit Page(int size) : nodes(static_cast<std::size_t>(size)) {
        // One node per column is what stb_rect_pack needs to never run out (its documentation).
        stbrp_init_target(&context, size, size, nodes.data(), size);
        stbrp_setup_heuristic(&context, STBRP_HEURISTIC_Skyline_default);
    }
};

AtlasPacker::AtlasPacker(int pageSize) : pageSize_(std::max(pageSize, 2 * kAtlasPadding + 1)) {}
AtlasPacker::~AtlasPacker() = default;
AtlasPacker::AtlasPacker(AtlasPacker&&) noexcept = default;
AtlasPacker& AtlasPacker::operator=(AtlasPacker&&) noexcept = default;

bool AtlasPacker::fits(glm::ivec2 size) const {
    return size.x > 0 && size.y > 0 && size.x <= maxImageSize() && size.y <= maxImageSize();
}

std::optional<AtlasRegion> AtlasPacker::pack(glm::ivec2 size) {
    const glm::ivec2 sizes[] = {size};
    return pack(std::span<const glm::ivec2>(sizes)).front();
}

std::vector<std::optional<AtlasRegion>> AtlasPacker::pack(std::span<const glm::ivec2> sizes) {
    std::vector<std::optional<AtlasRegion>> out(sizes.size());
    std::vector<std::size_t> pending;
    pending.reserve(sizes.size());
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        if (fits(sizes[i])) pending.push_back(i);
    }

    // Fill the existing pages first, oldest first, then open pages until everything is placed.
    // A new page always takes at least one rectangle, because each one fits an empty page.
    for (int page = 0; page < pageCount() && !pending.empty(); ++page) {
        packInto(page, sizes, pending, out);
    }
    while (!pending.empty()) {
        pages_.push_back(std::make_unique<Page>(pageSize_));
        const std::size_t before = pending.size();
        packInto(pageCount() - 1, sizes, pending, out);
        assert(pending.size() < before);
        if (pending.size() == before) break; // cannot happen; never loop forever
    }
    return out;
}

void AtlasPacker::packInto(int page, std::span<const glm::ivec2> sizes,
                           std::vector<std::size_t>& indices,
                           std::vector<std::optional<AtlasRegion>>& out) {
    Page& p = *pages_[static_cast<std::size_t>(page)];
    std::vector<stbrp_rect> rects(indices.size());
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const glm::ivec2 s = sizes[indices[i]];
        rects[i].id = static_cast<int>(i);
        rects[i].w = s.x + 2 * kAtlasPadding;
        rects[i].h = s.y + 2 * kAtlasPadding;
    }
    stbrp_pack_rects(&p.context, rects.data(), static_cast<int>(rects.size()));

    std::vector<std::size_t> left;
    for (std::size_t i = 0; i < rects.size(); ++i) {
        const std::size_t index = indices[i];
        if (!rects[i].was_packed) {
            left.push_back(index);
            continue;
        }
        const glm::ivec2 size = sizes[index];
        out[index] = AtlasRegion{
            .page = static_cast<std::uint16_t>(page),
            .pos = {rects[i].x + kAtlasPadding, rects[i].y + kAtlasPadding},
            .size = size,
            .capacity = size,
        };
        ++p.stats.regions;
        p.stats.padding +=
            static_cast<std::uint64_t>(rects[i].w) * static_cast<std::uint64_t>(rects[i].h) -
            static_cast<std::uint64_t>(size.x) * static_cast<std::uint64_t>(size.y);
        p.stats.reserved +=
            static_cast<std::uint64_t>(rects[i].w) * static_cast<std::uint64_t>(rects[i].h);
    }
    indices = std::move(left);
}

std::uint64_t AtlasPacker::usedArea(int page) const {
    if (page < 0 || page >= pageCount()) return 0;
    return usage(page).reserved;
}

AtlasPageStats AtlasPacker::usage(int page) const {
    if (page < 0 || page >= pageCount()) return {};
    return pages_[static_cast<std::size_t>(page)]->stats;
}

AtlasRegion spriteFrame(std::span<const AtlasRegion> images, const SplitSheets* sheets,
                        std::uint32_t id, glm::ivec2 pos, glm::ivec2 size) {
    if (sheets) {
        const auto sheet = sheets->find(id);
        if (sheet != sheets->end()) {
            const auto frame = sheet->second.find({pos.x, pos.y, size.x, size.y});
            return frame == sheet->second.end() ? AtlasRegion{} : frame->second;
        }
    }
    if (id >= images.size()) return {};
    auto region = images[id];
    if (size.x <= 0 || size.y <= 0 || region.size.x <= 0) return region;
    const auto lo = glm::clamp(pos, glm::ivec2(0), region.size);
    // Widen before addition to avoid overflow on untrusted source rectangles.
    const auto end = [](int start, int length, int limit) {
        return static_cast<int>(std::clamp<std::int64_t>(std::int64_t(start) + length, 0, limit));
    };
    const glm::ivec2 hi{end(pos.x, size.x, region.size.x), end(pos.y, size.y, region.size.y)};
    region.pos += lo;
    region.size = region.capacity = hi - lo;
    return region.size.y > 0 ? region : AtlasRegion{};
}

// --- Extrusion ---------------------------------------------------------------------------------

assets::Image extrudeImage(const assets::Image& image, int padding) {
    if (image.empty()) return {};
    padding = std::max(padding, 0);
    if (padding == 0) return image;
    assets::Image out(image.width + 2 * padding, image.height + 2 * padding);
    const auto bytes = 4 * std::size_t(image.width);
    for (int y = 0; y < out.height; ++y) {
        const int sy = std::clamp(y - padding, 0, image.height - 1);
        const auto* src = image.pixels.data() + std::size_t(sy) * bytes;
        auto* dst = out.pixels.data() + 4 * std::size_t(y) * std::size_t(out.width);
        std::memcpy(dst + 4 * std::size_t(padding), src, bytes);
        for (int x = 0; x < padding; ++x) {
            std::memcpy(dst + 4 * std::size_t(x), src, 4);
            std::memcpy(dst + 4 * std::size_t(out.width - 1 - x), src + bytes - 4, 4);
        }
    }
    return out;
}

} // namespace obskur::render
