#pragma once

// Light shafts and backdrop layers (ARCHITECTURE.md §9.10, roadmap M7.5).
//
// A LightShaft on an entity with a Transform is a slanted band of light falling onto its foot
// point: `length` pixels up the screen from the foot, `width` pixels across, leaning `slant`
// pixels right for each pixel up. It adds colour × intensity (linear) over the frame, strongest
// where it enters at the top, broken into drifting streaks by `noise` and quantised to `bands`
// steps with a world-anchored Bayer dither, so it reads as pixel art. Surfaces in front of its
// vertical plane hide it. With followSun it fades with the sun's light and is gone at night.
// Shafts shine in lit environments only; up to 32 are visible at once.
//
// A Backdrop is an image drawn behind everything, at maximum depth, wherever no geometry is:
// a sky, distant hills, the void under floating islands. Its top-left sits at `offset` target
// pixels while the camera is at the world origin and moves by `parallax` of the camera's motion
// (0: fixed to the screen, 1: with the world), plus `scroll` pixels per second of simulation.
// It repeats across x and/or y; texels with alpha below one half are holes. Layers draw by
// `order`, lowest farthest back. A backdrop takes no light: it is the background, as drawn,
// times `tint`. Up to 8 are drawn.

#include "sim/scene/reflect.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>

#include <cstdint>

namespace obskur::scene {

struct LightShaft {
    glm::u8vec4 color{255, 232, 190, 255};
    float intensity = 0.35f;
    float width = 12.0f;
    float length = 72.0f;
    float slant = 0.5f;
    float noise = 0.5f;
    int bands = 3;
    bool followSun = true;
    bool enabled = true;
};
OBSKUR_COMPONENT(LightShaft, color, intensity, width, length, slant, noise, bands, followSun,
                 enabled)

struct Backdrop {
    std::uint32_t image = 0; // as Sprite::image
    glm::vec2 offset{0.0f, 0.0f};
    glm::vec2 parallax{0.25f, 0.25f};
    glm::vec2 scroll{0.0f, 0.0f};
    bool repeatX = true;
    bool repeatY = false;
    int order = 0;
    glm::u8vec4 tint{255, 255, 255, 255};
    bool enabled = true;
};
OBSKUR_COMPONENT(Backdrop, image, offset, parallax, scroll, repeatX, repeatY, order, tint, enabled)

// Registers LightShaft and Backdrop with entt::meta (Scene's constructor calls it).
void registerAtmosphereComponents();

} // namespace obskur::scene
