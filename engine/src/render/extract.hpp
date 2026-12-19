#pragma once

// Extraction (ARCHITECTURE.md §9.2, roadmap M3.3): the only bridge from the simulation to the
// renderer. Once per displayed frame it reads the scene's sprites, interpolates each entity
// between its previous and current fixed-step transform with the frame's alpha, snaps the result
// to the pixel grid (§4.7), culls it against the view and appends quads to the render list. The
// renderer then draws the list and never iterates the registry. GL-free, so the headless unit
// tests link it (obskur_render_policy).

#include "core/arena.hpp"
#include "render/atlas_packer.hpp"
#include "render/pick.hpp"
#include "render/quad.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace obskur::scene {
class Scene;
struct Environment;
} // namespace obskur::scene

namespace obskur::fx {
struct RevealFocus;
}
namespace obskur::render {

// A single selection and interpolation rule for both the mask and sprite occlusion.
struct RevealTarget {
    glm::vec3 foot;
    const fx::RevealFocus* settings;
};
std::optional<RevealTarget> revealTarget(const scene::Scene& scene, float alpha);

struct ExtractDesc {
    // The world pixel at framebuffer pixel (0, 0) (CameraView::origin) and the framebuffer size.
    glm::ivec2 origin{0, 0};
    glm::ivec2 target{0, 0};
    // Interpolation between the previous (0) and current (1) fixed step, from Loop::alpha().
    float alpha = 1.0f;
    // Sprite::image indexes this table; sprites with an image outside it, or whose region is empty
    // (an image asset still loading), are skipped.
    std::span<const AtlasRegion> images{};
    // The texture array the images live in, by the batcher's numbering.
    std::uint32_t texture = 0;
    // A white texel, which pixel particles draw (M8.1); empty: pixel particles are skipped.
    AtlasRegion pixel{};
    // Simulation time in seconds, for the wind field's gusts (sprites with sway, M8.2).
    double seconds = 0.0;
    // When set, every sprite quad appended is also recorded here with its entity, for picking
    // (render/pick.hpp, M10.1). Not cleared first; particles are not recorded.
    std::vector<PickEntry>* picks = nullptr;
    float artPixelsPerUnit = 1.0f;
    const SplitSheets* sheets = nullptr;
};

struct ExtractStats {
    std::size_t sprites = 0; // visible Sprite components considered
    std::size_t culled = 0; // of those, entirely outside the view
    std::size_t quads = 0; // quads appended
    std::size_t skipped = 0; // sprites without a valid image
    std::size_t particles = 0; // particle quads appended (included in quads)
    std::size_t reflections = 0; // reflection quads appended (included in quads), M8.5
    std::size_t layers = 0; // sprite layer quads appended (included in quads), M12.5
};

// The reflection quad (Layer::Reflection, M8.5) of a billboard drawn at `at` (target pixels,
// its top-left) with `pivot`, `region` and its foot at height footZ, or nullopt when it would
// be off screen or reflections are off. The rect covers every row the sprite can mirror to,
// padded by the ripple; the reflection shader finds the water's height per pixel. The quad's
// plane carries (footZ, foot row, top row) instead of a nearness plane, and glow the padding.
std::optional<QuadInstance> reflectionQuad(glm::ivec2 at, glm::ivec2 pivot,
                                           const AtlasRegion& region, float footZ,
                                           const scene::Environment& env, glm::ivec2 target,
                                           float density = 1.0f);

// The interpolated foot point of a transform pair: prev + (cur − prev)·alpha.
glm::vec3 interpolate(glm::vec3 previous, glm::vec3 current, float alpha);

// Appends the scene's sprites and particles (M8.1) to `out` (which it does not clear). Order inside
// each layer is the §9.2 opaque order: by pipeline, then by entity id, so equal-nearness sprites
// tie in stable entity order (§4.7) whatever the registry's storage order. Scratch memory comes
// from `arena`; with the render list's grow-only storage, steady frames allocate nothing from the
// heap.
ExtractStats extract(const scene::Scene& scene, const ExtractDesc& desc, FrameArena& arena,
                     RenderList& out);

} // namespace obskur::render
