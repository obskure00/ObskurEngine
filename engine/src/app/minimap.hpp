#pragma once

// The optional minimap (ARCHITECTURE.md §15.10, roadmap M13.7): a small isometric picture of the
// map's height grid in a corner of the UI target, centred on the player, with markers.
//
// The picture is drawn once per map (minimapImage): every cell is a 2 × 2 block placed as the
// cells' diamonds are, so it reads like the world at an eighth of the size. Ground is lighter
// the higher it stands, cells above a lower neighbour to the south or east are darkened like a
// cliff edge, and holes stay clear. Markers (the player, party members, nearby enemies, warps)
// are drawn over it each frame.

#include "sim/assets/image.hpp"
#include "ui/draw_list.hpp"
#include "ui/layout.hpp"

#include <glm/vec2.hpp>

#include <span>
#include <vector>

namespace obskur::world {
class TileMap;
}

namespace obskur {

struct MinimapDesc {
    bool enabled = false;
    glm::ivec2 size{56, 40};  // the picture, in UI pixels
    glm::ivec2 margin{4, 4};  // from the top-right corner of the view
    float enemyRange = 160.0f; // world units from the player within which enemies show
    ui::Colour back{16, 14, 24, 200};
    ui::Colour frame{200, 190, 160, 255};
};

struct MinimapMarker {
    glm::vec2 world{0.0f};   // world xy
    ui::Colour colour{255, 255, 255, 255};
    int size = 2;            // pixels square
};

// Stock marker colours.
inline constexpr ui::Colour kMinimapPlayer{255, 255, 255, 255};
inline constexpr ui::Colour kMinimapParty{96, 220, 120, 255};
inline constexpr ui::Colour kMinimapEnemy{230, 70, 70, 255};
inline constexpr ui::Colour kMinimapBoss{255, 120, 40, 255};
inline constexpr ui::Colour kMinimapWarp{250, 220, 90, 255};

// The map's picture (floor 0): (2 · (w + h) + 2) × (w + h + 2) pixels.
assets::Image minimapImage(const world::TileMap& map);
// Where world point p falls in that picture.
glm::vec2 minimapPixel(const world::TileMap& map, glm::vec2 p);

// What drawMinimap drew (for tests).
struct MinimapReport {
    bool drawn = false;
    ui::Rect rect;                          // the frame
    std::vector<glm::ivec2> markers;        // the markers' centres in UI pixels, those shown
};

// Draws the picture (texture of imageSize, made from minimapImage) around `focus` (a world xy)
// into the view's top-right corner, then the markers inside it.
MinimapReport drawMinimap(ui::DrawList& list, ui::TextureId texture, glm::ivec2 imageSize,
                          const world::TileMap& map, glm::ivec2 view, glm::vec2 focus,
                          std::span<const MinimapMarker> markers, const MinimapDesc& desc,
                          glm::ivec2 offset = {});

} // namespace obskur
