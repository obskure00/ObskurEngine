#pragma once

#include "sim/scene/reflect.hpp"

#include <glm/ext/vector_float2.hpp>
#include <glm/ext/vector_int2.hpp>
#include <glm/ext/vector_uint4_sized.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Core components (ARCHITECTURE.md §7.2): plain aggregates, reflected through OBSKUR_COMPONENT.

namespace obskur::scene {

// An entity's foot point in world units (§4.1): +x east, +y south, +z up.
struct Transform {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};
OBSKUR_COMPONENT(Transform, x, y, z)

// Transform at the start of the current fixed step. Scene::step copies it before the systems
// run; extraction interpolates between the two with the frame's alpha (§9.2). Added and kept up
// to date by the scene, not by game code; Scene::teleport sets both, so a jump is not smeared.
struct PreviousTransform {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// How a sprite's quad gets its nearness plane (§4.3, §4.6).
enum class SpriteKind : std::uint8_t {
    Billboard, // upright card through the foot point, facing the camera (characters, trees)
    Flat,      // lying at the foot point's height (rugs, decals, cliff tops)
    SouthFace, // upright with normal +y through the foot point
    EastFace,  // upright with normal +x through the foot point
    Segment,   // upright through the entity's SegmentProp, a segment at any angle (§4.6)
};

// A sprite drawn at the entity's foot point. pivot is relative to the drawn part (srcPos). image
// indexes the image table that the renderer
// resolves to atlas regions: for an image asset, its handle's id (Engine::spriteImages); the
// component holds no reference, so whoever spawns it keeps the handle (or its load group); pivot is
// the texel of the image that sits on the foot point. tint is RGBA8, white copies the art exactly;
// flip takes the renderer's flip bits (1 = horizontal, 2 = vertical); depthBias is added to the
// nearness (positive = nearer); overlay draws after the opaques without writing depth (§4.6);
// translucent blends the art's alpha over the lit scene, far to near, lit per sprite (§9.9).
struct Sprite {
    std::uint32_t image = 0;
    glm::ivec2 pivot{0, 0};
    // The part of the image to draw, in image pixels: a sprite sheet's frame (the Animator writes
    // it). A zero size draws the whole image.
    glm::ivec2 srcPos{0, 0};
    glm::ivec2 srcSize{0, 0};
    SpriteKind kind = SpriteKind::Billboard;
    std::uint8_t flip = 0;
    glm::u8vec4 tint{255, 255, 255, 255};
    float depthBias = 0.0f;
    bool overlay = false;
    bool translucent = false;
    bool visible = true;
    // How strongly its emissive texels feed bloom (§9.7, roadmap M7.6): one glowing object can
    // outshine another. 0 to 255; the emissive colour itself is drawn as authored.
    float emissiveStrength = 1.0f;
    // Wind sway (§11, roadmap M8.2): foliage bends with the wind field (fx/wind.hpp) by sway
    // pixels at its top row per unit of fx::swayAt, sheared row by row in whole pixels (the
    // bottom row stays put, the shift grows with the square of the height), so clusters keep
    // their shape. 0: still.
    float sway = 0.0f;
    // Water reflections (§11, roadmap M8.5): a billboard mirrors into the water below it.
    bool reflect = false;
    // Palette fx (§9.11, roadmap M8.6, sim/fx/palette.hpp): the scene's cycle and swap tables
    // it uses, 1-based (0: none). Setting swap is how a damage flash or team colour is shown.
    std::uint8_t cycle = 0;
    std::uint8_t swap = 0;
    // Occlusion reveal (§4.6, roadmap M8.7, fx/reveal.hpp): canopies and roofs dither out
    // around the reveal focus when they are in front of it.
    bool reveal = false;
    // A hit flash (§15.6, roadmap M12.7): every opaque texel shows the tint as its own light,
    // so the sprite's silhouette flashes in one colour whatever the lighting.
    bool flash = false; // runtime: the hit flash draws the sprite as solid tint (M12.7)
};
OBSKUR_COMPONENT(Sprite, image, pivot, srcPos, srcSize, kind, flip, tint, depthBias, overlay,
                 translucent, visible, emissiveStrength, sway, reflect, cycle, swap, reveal)

// A local time scale (§15.6, roadmap M12.7): the entity's animation advances at dt · scale.
// Hitstop sets it to 0 for a few frames.
struct TimeScale {
    float scale = 1.0f;
};
OBSKUR_COMPONENT(TimeScale, scale)

// Sprite layers (§15.4, roadmap M12.5): parts such as armour and weapons drawn with the entity's
// Sprite: the same frame rectangle, pivot and flip (a layer sheet has the body sheet's layout, so
// one animation timeline drives them all), at the same depth, in a stable order. Order below 0
// draws under the body, above 0 over it; equal orders keep their list order. The engine loads
// each layer's `path` (a sprite sheet .json or an image) and writes `image`.
struct SpriteLayer {
    std::string name; // what owns it, e.g. an equipment slot
    std::string path; // the layer's sheet or image (a virtual path)
    std::uint32_t image = 0; // its asset id, written by the engine from path
    int order = 1;
    glm::u8vec4 tint{255, 255, 255, 255};
    std::uint8_t swap = 0; // a palette swap for this layer (0: the Sprite's)
    bool visible = true;
};

struct SpriteLayers {
    std::vector<SpriteLayer> layers; // sorted by order (set keeps it so)

    // Adds the layer, or replaces the one with its name, keeping the order sorted.
    void set(SpriteLayer layer);
    bool remove(std::string_view name);
    const SpriteLayer* find(std::string_view name) const;
};

// A segment upright (§4.6, roadmap M4.6): a fence, wall or ledge whose base runs from the foot
// point (Transform) to foot + b in the xy plane, at any angle. With SpriteKind::Segment its
// sprite is drawn on the vertical plane through the segment; with section > 0 the image is one
// section of that many world units along the segment, repeated (round(|b| / section) copies,
// spaced evenly, each placed by the pivot at its start). A solid prop gets a static Box2D segment
// solid over [z, z + height) (§8.1). The prop does not move once added.
struct SegmentProp {
    glm::vec2 b{16.0f, 0.0f};
    float section = 0.0f;
    float height = 16.0f;
    bool solid = true;
};
OBSKUR_COMPONENT(SegmentProp, b, section, height, solid)

// The physics group of a segment prop's collider (PhysicsWorld::setStaticSegments).
inline std::uint32_t segmentGroup(entt::entity e) {
    return 0x40000000u | (static_cast<std::uint32_t>(entt::to_entity(e)) & 0x3fffffffu);
}

// A display name for the editor's entity list (§17, M10.2): a Tiled object's name, a prefab's
// file name, or whatever the game sets.
struct Name {
    std::string name;
};
OBSKUR_COMPONENT(Name, name)

// Identifies a map object across loads (§7.5, §15.1): the map (a hash of its virtual path) and
// the Tiled object id within it.
struct PersistentId {
    std::uint32_t map = 0;
    std::uint32_t object = 0;
};
OBSKUR_COMPONENT(PersistentId, map, object)

// Marks an entity for destruction at the end of the current phase (§7.2). Use
// Scene::destroyLater rather than adding it directly.
struct PendingDestroy {};
OBSKUR_TAG_COMPONENT(PendingDestroy)

// Registers the core components with entt::meta. Scene's constructor calls it.
void registerCoreComponents();

} // namespace obskur::scene
