#pragma once

// Occlusion reveal (ARCHITECTURE.md §4.6, roadmap M8.7). The entity with a RevealFocus (the one
// with the lowest id, if several) is the focus: pixels of sprites and tiles flagged to reveal
// (Sprite::reveal, the Tiled tile property `reveal`) that are nearer than its foot and within
// `radius` pixels of a point `height` pixels above it are dithered out, screen-door fashion, so
// the player stays visible behind canopies and roofs while the G-buffer keeps binary alpha.
// `strength` of them go in the inner 60 % of the circle, fading to none at its edge; the
// pattern is a 4 × 4 Bayer matrix anchored to the world, so it does not crawl as the camera
// moves.

#include "sim/scene/reflect.hpp"

namespace obskur::fx {

struct RevealFocus {
    float radius = 28.0f;
    float height = 12.0f;
    float strength = 0.75f;
    bool enabled = true;
};
OBSKUR_COMPONENT(RevealFocus, radius, height, strength, enabled)

} // namespace obskur::fx
