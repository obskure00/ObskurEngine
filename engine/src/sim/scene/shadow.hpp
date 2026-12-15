#pragma once

// Grounding shadows (ARCHITECTURE.md §9.8, roadmap M6.1). A BlobShadow on an entity with a
// Transform draws a flat, two-step disc of darkness on the ground under its foot: at the body's
// groundZ when it has a physics Body, else at the highest floor at or below its foot (or its
// own z off the map). The disc only darkens pixels that show that ground, so the entity's own
// feet, walls and lower ground stay unshadowed. As the entity rises above the ground the disc
// shrinks to half its radius and fades to 30% of its strength over `fadeHeight`.

#include "sim/scene/reflect.hpp"

namespace obskur::scene {

struct BlobShadow {
    float radius = 6.0f;      // world units
    float strength = 0.6f;    // 0 none … 1 black, at the core
    float fadeHeight = 48.0f; // height above the ground at which it is smallest and faintest
    bool enabled = true;
};
OBSKUR_COMPONENT(BlobShadow, radius, strength, fadeHeight, enabled)

// A silhouette shadow (§9.8, roadmap M6.2): the entity's Sprite (as a billboard) sheared onto
// the ground under it along the sun, removing `strength` of the sun's light there. It lies only
// on the ground at the entity's ground height; walls and lower ground take shadows from the
// heightfield (M6.3, M6.4). Drawn in lit environments while the sun is up.
struct SilhouetteShadow {
    float strength = 1.0f;
    bool enabled = true;
};
OBSKUR_COMPONENT(SilhouetteShadow, strength, enabled)

// The disc's radius and strength for an entity `height` above its ground.
struct BlobSize {
    float radius = 0.0f;
    float strength = 0.0f;
};
BlobSize blobAtHeight(const BlobShadow& blob, float height);

// Registers BlobShadow and SilhouetteShadow with entt::meta (Scene's constructor calls it).
void registerShadowComponents();

} // namespace obskur::scene
