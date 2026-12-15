#pragma once

// Palette cycling and swaps (ARCHITECTURE.md §9.11, roadmap M8.6).
//
// Cycling: a cycle table is a ring of up to 16 key colours. A texel whose colour is exactly key
// i shows key (i + step) mod n instead, where step = floor(t / stepSeconds) mod n advances with
// the simulation clock, so water, lava and waterfalls flow without new frames. Sprites name a
// table with Sprite::cycle and tiles with the Tiled property `cycle` (1-based; 0: none).
//
// Swaps: a swap table maps up to 16 key colours to others: team colours, a damage flash. A
// sprite names one with Sprite::swap (1-based; 0: none). Swaps apply after cycling.
//
// Matching is exact on the 8-bit sRGB codes, before the tint, so only the authored key colours
// change and texels keep their place (texel integrity, §1.2). The tables live in the scene; the
// renderer uploads them to a small texture when they change.

#include <glm/ext/vector_uint3_sized.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace obskur::fx {

inline constexpr std::size_t kMaxPaletteKeys = 16;
inline constexpr std::size_t kMaxCycleTables = 15;
inline constexpr std::size_t kMaxSwapTables = 255;

struct PaletteCycle {
    std::vector<glm::u8vec3> keys; // the ring, at most kMaxPaletteKeys (the rest are ignored)
    float stepSeconds = 0.15f;     // how long each step shows (≤ 0: still)
};

struct PaletteSwap {
    std::vector<std::pair<glm::u8vec3, glm::u8vec3>> pairs; // from, to; at most kMaxPaletteKeys
};

// The scene's tables. Indices are 1-based as sprites and tiles name them; setting a table past
// the end grows the list with empty ones. revision() changes whenever a table does, to a value
// no other table set has had.
class PaletteTables {
public:
    void setCycle(std::size_t index, PaletteCycle cycle);
    void setSwap(std::size_t index, PaletteSwap swap);
    const PaletteCycle* cycle(std::size_t index) const;
    const PaletteSwap* swap(std::size_t index) const;
    const std::vector<PaletteCycle>& cycles() const { return cycles_; }
    const std::vector<PaletteSwap>& swaps() const { return swaps_; }
    std::uint64_t revision() const { return revision_; }

private:
    std::vector<PaletteCycle> cycles_;
    std::vector<PaletteSwap> swaps_;
    std::uint64_t revision_ = 0;
};

// The step a cycle shows at `seconds`: floor(seconds / stepSeconds) mod its key count.
int cycleStep(const PaletteCycle& cycle, double seconds);

// What a texel colour becomes under a cycle (at `step`) and then a swap; either may be null.
// The CPU reference for the shader.
glm::u8vec3 applyPalette(glm::u8vec3 colour, const PaletteCycle* cycle, int step,
                         const PaletteSwap* swap);

} // namespace obskur::fx
