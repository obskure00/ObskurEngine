#include "render/atlas.hpp"

#include "gfx/debug.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include <format>

#include <algorithm>
#include <utility>

namespace obskur::render {

Atlas::Atlas(AtlasDesc desc) : desc_(std::move(desc)), packer_(desc_.pageSize) {}

std::optional<AtlasRegion> Atlas::add(const assets::Image& image) {
    // Match the entire allocation. Overwriting it replaces every alpha bit
    // and every padding texel, even after an in-place shrink on hot reload.
    const auto it = available_.find({image.width, image.height});
    if (it == available_.end()) return add(std::span<const assets::Image>(&image, 1)).front();
    auto& slots = it->second;
    AtlasRegion slot = slots.back();
    slots.pop_back();
    if (slots.empty()) available_.erase(it);
    slot.size = slot.capacity;
    write(slot, image);
    if (material_) setMaterial(slot, assets::Image(image.width, image.height, kNeutralMaterial));
    if (emissive_) setEmissive(slot, assets::Image(image.width, image.height));
    return slot;
}

void Atlas::release(AtlasRegion& region) {
    if (region.size.x <= 0 || region.size.y <= 0) return;
    available_[{region.capacity.x, region.capacity.y}].push_back(region);
    region = {};
}

void Atlas::forgetSheet(std::uint32_t id) {
    const auto found = sheets_.find(id);
    if (found == sheets_.end()) return;
    for (auto& entry : found->second) release(entry.second);
    sheets_.erase(found);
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
    s.rejectedFrames = rejectedFrames_;
    s.channelBytes =
        (material_ ? material_.byteSize() : 0) + (emissive_ ? emissive_.byteSize() : 0);
    if (s.pages > 0) {
        std::uint64_t used = 0;
        for (int p = 0; p < s.pages; ++p) {
            s.usage.push_back(packer_.usage(p));
            used += s.usage.back().reserved;
        }
        const double area = static_cast<double>(pageSize()) * static_cast<double>(pageSize());
        s.fill = static_cast<double>(used) / (area * s.pages);
    }
    return s;
}

namespace {
assets::Image cropFrame(const assets::Image& image, FrameRect rect) {
    const auto [x, y, w, h] = rect;
    assets::Image out(w, h);
    for (int row = 0; row < h; ++row) {
        const auto offset =
            (static_cast<std::size_t>(y + row) * static_cast<std::size_t>(image.width) +
             static_cast<std::size_t>(x)) *
            4;
        const auto stride = static_cast<std::size_t>(w) * 4;
        std::copy_n(image.pixels.data() + offset, stride,
                    out.pixels.data() + static_cast<std::size_t>(row) * stride);
    }
    return out;
}
} // namespace

bool Atlas::splitSheet(std::uint32_t id, const anim::SpriteSheet& sheet, std::string& error) {
    error.clear();
    const int limit = packer_.maxImageSize();
    const auto& image = sheet.albedo;
    if (sheet.frames.empty()) {
        error = "cannot split a sheet without frames";
        return false;
    }
    for (const auto* channel : {&sheet.normal, &sheet.depth, &sheet.emissive}) {
        if (*channel && ((*channel)->width != image.width || (*channel)->height != image.height)) {
            error = "material or emissive sheet dimensions differ from albedo";
            rejectedFrames_ += sheet.frames.size();
            return false;
        }
    }
    // Validate the whole sheet before changing any live slot. Multiple tags can
    // reuse a rectangle, so upload each distinct source rectangle only once.
    SheetFrames next;
    for (std::size_t i = 0; i < sheet.frames.size(); ++i) {
        const auto& f = sheet.frames[i];
        const int x = f.pos.x, y = f.pos.y, w = f.size.x, h = f.size.y;
        if (x < 0 || y < 0 || w < 1 || h < 1 || w > limit || h > limit || x > image.width - w ||
            y > image.height - h) {
            ++rejectedFrames_;
            if (error.empty())
                error = std::format("frame {} at ({},{}) is {}x{}, sheet {}x{}, supported frame "
                                    "1x1 to {}x{} ({} px padding per edge)",
                                    i, x, y, w, h, image.width, image.height, limit, limit,
                                    kAtlasPadding);
            continue;
        }
        next.try_emplace({x, y, w, h});
    }
    if (!error.empty()) return false;
    const auto previous = sheets_.find(id);
    // Reserve new slots first, leaving the old mapping live if capacity runs out.
    for (auto& [rect, region] : next) {
        if (previous != sheets_.end() && previous->second.contains(rect)) continue;
        auto placed = add(cropFrame(image, rect));
        if (!placed) {
            ++rejectedFrames_;
            // Matching live rectangles still have empty entries in next.
            for (auto& entry : next) release(entry.second);
            error = std::format("atlas full for frame at ({},{}) of size {}x{} (limit {}x{})",
                                rect[0], rect[1], rect[2], rect[3], limit, limit);
            return false;
        }
        region = *placed;
    }
    const auto material = sheet.material();
    const auto glow = sheet.emissiveMap();
    for (auto& [rect, region] : next) {
        if (region.size.x == 0) {
            const auto& slot = previous->second.at(rect);
            region = replace(slot, cropFrame(image, rect)).value();
        }
        if (material || material_)
            setMaterial(region, material ? cropFrame(*material, rect)
                                         : assets::Image(rect[2], rect[3], kNeutralMaterial));
        if (glow || emissive_)
            setEmissive(region, glow ? cropFrame(*glow, rect) : assets::Image(rect[2], rect[3]));
    }
    if (previous != sheets_.end()) {
        for (auto& [rect, region] : previous->second)
            if (!next.contains(rect)) release(region);
    }
    sheets_.insert_or_assign(id, std::move(next));
    return true;
}

bool Atlas::ensurePages() {
    const int pages = pageCount();
    if (pages == 0) return true;
    if (!texture_) {
        texture_ = gfx::TextureArray::create({.size = {pageSize(), pageSize()},
                                              .layers = pages,
                                              .format = gfx::TextureFormat::RGBA8,
                                              .filter = gfx::TextureFilter::Nearest,
                                              .label = desc_.label,
                                              .group = gfx::TextureGroup::Atlas});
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
                                           .label = label,
                                           .group = gfx::TextureGroup::Atlas});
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
