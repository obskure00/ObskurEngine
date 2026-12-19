#pragma once

#include "sim/anim/sprite_sheet.hpp"
#include "sim/fx/palette.hpp"
#include "sim/scene/components.hpp"

namespace obskur::anim {

// Offsets are measured in already mirrored art pixels, relative to the body
// frame. The strings borrow the layer sheet. A warning suppresses only this part.
struct LayerPlacement {
    glm::ivec2 offset{};
    int order = 0;
    std::string_view socket{};
    std::string_view warning{};
};

LayerPlacement placeLayer(const Frame& body, const Frame& part, const scene::SpriteLayer& layer,
                          Direction facing, std::uint8_t flip);

struct PaperDoll {
    assets::Image image;
    glm::ivec2 pivot{};
    std::vector<std::string> order;
    std::vector<std::string> warnings;
};

// Unlit, transparent composite for the Inspector. Frame selection never mutates
// the actor. Parts use the same attachment and draw order as world extraction.
PaperDoll paperDoll(const assets::AssetManager& assets, const SpriteSheet& body, int frame,
                    Direction facing, const scene::Sprite& sprite,
                    const scene::SpriteLayers& layers, const fx::PaletteTables& palette);
} // namespace obskur::anim
