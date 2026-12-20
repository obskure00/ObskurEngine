#include "app/minimap.hpp"

#include "sim/world/tile_map.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>

namespace obskur {

namespace {

glm::u8vec4 groundColour(int level, bool edge) {
    const int shade = std::clamp(96 + level * 32, 40, 240);
    const float dim = edge ? 0.65f : 1.0f;
    const auto c = [&](float f) {
        return static_cast<std::uint8_t>(std::clamp(float(shade) * f * dim, 0.0f, 255.0f));
    };
    return {c(0.78f), c(1.0f), c(0.72f), 255};
}

} // namespace

glm::vec2 minimapPixel(const world::TileMap& map, glm::vec2 p) {
    const float ts = static_cast<float>(map.tileSize());
    const glm::vec2 c = p / ts; // cells
    return {2.0f * (c.x - c.y) + 2.0f * float(map.height()) + 1.0f, c.x + c.y + 1.0f};
}

assets::Image minimapImage(const world::TileMap& map) {
    const int w = map.width();
    const int h = map.height();
    assets::Image img(2 * (w + h) + 2, w + h + 2, {0, 0, 0, 0});
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int level = map.level({x, y});
            if (level == world::kHole) continue;
            const auto lower = [&](glm::ivec2 n) {
                const int l = map.level(n);
                return map.contains(n) && l != world::kHole && l < level;
            };
            const glm::u8vec4 colour = groundColour(level, lower({x + 1, y}) || lower({x, y + 1}));
            const int u = 2 * (x - y) + 2 * h;
            const int v = x + y + 1;
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const int px = u + dx;
                    const int py = v + dy;
                    if (px >= 0 && py >= 0 && px < img.width && py < img.height) {
                        img.set(px, py, colour);
                    }
                }
            }
        }
    }
    return img;
}

MinimapReport drawMinimap(ui::DrawList& list, ui::TextureId texture, glm::ivec2 imageSize,
                          const world::TileMap& map, glm::ivec2 view, glm::vec2 focus,
                          std::span<const MinimapMarker> markers, const MinimapDesc& desc,
                          glm::ivec2 offset) {
    MinimapReport report;
    if (!desc.enabled || desc.size.x <= 0 || desc.size.y <= 0) return report;
    const ui::Rect frame{offset +
                             glm::ivec2{view.x - desc.margin.x - desc.size.x - 2, desc.margin.y},
                         {desc.size.x + 2, desc.size.y + 2}};
    const ui::Rect inner{frame.pos + glm::ivec2(1), desc.size};
    list.rect(frame, desc.back);

    // The window of the picture around the focus, clipped to the picture.
    const glm::vec2 centre = minimapPixel(map, focus);
    const glm::ivec2 origin{static_cast<int>(std::floor(centre.x)) - desc.size.x / 2,
                            static_cast<int>(std::floor(centre.y)) - desc.size.y / 2};
    const glm::ivec2 lo = glm::max(origin, glm::ivec2(0));
    const glm::ivec2 hi = glm::min(origin + desc.size, imageSize);
    if (hi.x > lo.x && hi.y > lo.y) {
        list.image(texture, {lo.x, lo.y, hi.x - lo.x, hi.y - lo.y},
                   {inner.pos + (lo - origin), hi - lo});
    }
    for (const MinimapMarker& m : markers) {
        const glm::vec2 px = minimapPixel(map, m.world);
        const glm::ivec2 at = inner.pos + glm::ivec2(glm::floor(px)) - origin;
        const int half = m.size / 2;
        const ui::Rect r{at - glm::ivec2(half), glm::ivec2(m.size)};
        if (r.pos.x < inner.pos.x || r.pos.y < inner.pos.y || r.right() > inner.right() ||
            r.bottom() > inner.bottom()) {
            continue;
        }
        list.rect(r, m.colour);
        report.markers.push_back(at);
    }
    list.frame(frame, desc.frame);
    report.drawn = true;
    report.rect = frame;
    return report;
}

} // namespace obskur
