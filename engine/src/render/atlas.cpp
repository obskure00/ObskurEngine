#include "render/atlas.hpp"

#include "gfx/debug.hpp"

#include <algorithm>
#include <utility>

namespace obskur::render {

Atlas::Atlas(AtlasDesc desc) : desc_(std::move(desc)), packer_(desc_.pageSize) {}

std::optional<AtlasRegion> Atlas::add(const assets::Image& image) {
    return add(std::span<const assets::Image>(&image, 1)).front();
}

std::vector<std::optional<AtlasRegion>> Atlas::add(std::span<const assets::Image> images) {
    std::vector<glm::ivec2> sizes;
    sizes.reserve(images.size());
    for (const assets::Image& image : images) sizes.emplace_back(image.width, image.height);

    std::vector<std::optional<AtlasRegion>> regions = packer_.pack(sizes);
    const bool allPages = ensurePages();
    const gfx::DebugGroup group("atlas upload");
    for (std::size_t i = 0; i < regions.size(); ++i) {
        if (!regions[i]) continue;
        if (!allPages && regions[i]->page >= texture_.layers()) {
            regions[i].reset(); // the texture array cannot hold this page
            continue;
        }
        write(*regions[i], images[i]);
        ++regions_;
    }
    return regions;
}

std::optional<AtlasRegion> Atlas::replace(const AtlasRegion& region, const assets::Image& image) {
    if (image.empty() || image.width > region.capacity.x || image.height > region.capacity.y ||
        region.page >= pageCount() || !texture_) {
        return std::nullopt;
    }
    // Clear the whole slot, padding included, so no texel of the old image survives.
    const glm::ivec2 slotPos = region.pos - kAtlasPadding;
    const glm::ivec2 slotSize = region.capacity + 2 * kAtlasPadding;
    const assets::Image clear(slotSize.x, slotSize.y);
    texture_.upload(region.page, slotPos, slotSize, clear.pixels.data());
    masks_[region.page].clear(region.pos, region.capacity);

    AtlasRegion updated = region;
    updated.size = {image.width, image.height};
    write(updated, image);
    return updated;
}

bool Atlas::opaqueAt(int page, glm::ivec2 texel) const {
    if (page < 0 || page >= static_cast<int>(masks_.size())) return false;
    return masks_[static_cast<std::size_t>(page)].test(texel);
}

AtlasStats Atlas::stats() const {
    AtlasStats s{
        .pageSize = pageSize(),
        .pages = pageCount(),
        .layers = texture_ ? texture_.layers() : 0,
        .regions = regions_,
        .bytes = texture_ ? texture_.byteSize() : 0,
    };
    if (s.pages > 0) {
        std::uint64_t used = 0;
        for (int p = 0; p < s.pages; ++p) used += packer_.usedArea(p);
        const double area = static_cast<double>(pageSize()) * static_cast<double>(pageSize());
        s.fill = static_cast<double>(used) / (area * s.pages);
    }
    return s;
}

bool Atlas::ensurePages() {
    const int pages = pageCount();
    if (pages == 0) return true;
    if (!texture_) {
        texture_ = gfx::TextureArray::create({.size = {pageSize(), pageSize()},
                                              .layers = pages,
                                              .format = gfx::TextureFormat::RGBA8,
                                              .filter = gfx::TextureFilter::Nearest,
                                              .label = desc_.label});
        // New layers start undefined; clear them so unused texels read as transparent.
        const assets::Image empty(pageSize(), pageSize());
        for (int layer = 0; layer < texture_.layers(); ++layer) {
            texture_.upload(layer, {0, 0}, {pageSize(), pageSize()}, empty.pixels.data());
        }
    } else if (texture_.layers() < pages) {
        // Grow geometrically, so adding pages one at a time copies each layer O(1) times.
        const int before = texture_.layers();
        texture_.resizeLayers(std::max(pages, before * 2));
        const assets::Image empty(pageSize(), pageSize());
        for (int layer = before; layer < texture_.layers(); ++layer) {
            texture_.upload(layer, {0, 0}, {pageSize(), pageSize()}, empty.pixels.data());
        }
    }
    if (material_) ensureMaterialLayers();
    if (emissive_) ensureEmissiveLayers();
    while (static_cast<int>(masks_.size()) < std::min(pages, texture_.layers())) {
        masks_.emplace_back(glm::ivec2(pageSize()));
    }
    return texture_.layers() >= pages;
}

assets::Image materialFromNormalMap(const assets::Image& normal) {
    assets::Image out(normal.width, normal.height, kNeutralMaterial);
    for (int y = 0; y < normal.height; ++y) {
        for (int x = 0; x < normal.width; ++x) {
            const glm::u8vec4 n = normal.at(x, y);
            if (assets::isOpaque(n)) out.set(x, y, {n.r, n.g, n.b, kNeutralMaterial.a});
        }
    }
    return out;
}

bool Atlas::setMaterial(const AtlasRegion& region, const assets::Image& material) {
    if (!texture_ || region.page >= texture_.layers() || material.width != region.size.x ||
        material.height != region.size.y || material.empty()) {
        return false;
    }
    ensureMaterialLayers();
    const assets::Image padded = extrudeImage(material, kAtlasPadding);
    material_.upload(region.page, region.pos - kAtlasPadding, {padded.width, padded.height},
                     padded.pixels.data());
    return true;
}

bool Atlas::setEmissive(const AtlasRegion& region, const assets::Image& emissive) {
    if (!texture_ || region.page >= texture_.layers() || emissive.width != region.size.x ||
        emissive.height != region.size.y || emissive.empty()) {
        return false;
    }
    ensureEmissiveLayers();
    const assets::Image padded = extrudeImage(emissive, kAtlasPadding);
    emissive_.upload(region.page, region.pos - kAtlasPadding, {padded.width, padded.height},
                     padded.pixels.data());
    return true;
}

void Atlas::ensureMaterialLayers() {
    ensureLayers(material_, kNeutralMaterial, " material");
}

void Atlas::ensureEmissiveLayers() {
    ensureLayers(emissive_, {0, 0, 0, 0}, " emissive");
}

void Atlas::ensureLayers(gfx::TextureArray& array, glm::u8vec4 fill, std::string_view suffix) {
    const int layers = texture_ ? texture_.layers() : 0;
    if (layers == 0) return;
    const int before = array ? array.layers() : 0;
    if (before >= layers) return;
    if (!array) {
        const std::string label = desc_.label + std::string(suffix);
        array = gfx::TextureArray::create({.size = {pageSize(), pageSize()},
                                           .layers = layers,
                                           .format = gfx::TextureFormat::RGBA8,
                                           .filter = gfx::TextureFilter::Nearest,
                                           .label = label});
    } else {
        array.resizeLayers(layers);
    }
    const assets::Image blank(pageSize(), pageSize(), fill);
    for (int layer = before; layer < array.layers(); ++layer) {
        array.upload(layer, {0, 0}, {pageSize(), pageSize()}, blank.pixels.data());
    }
}

void Atlas::write(const AtlasRegion& region, const assets::Image& image) {
    const assets::Image padded = extrudeImage(image, kAtlasPadding);
    texture_.upload(region.page, region.pos - kAtlasPadding, {padded.width, padded.height},
                    padded.pixels.data());
    masks_[region.page].write(region.pos, image);
}

} // namespace obskur::render
