#pragma once

#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace obskur::gfx {

// Requested single-level texel storage owned by the render thread. Excludes
// driver padding, residency, external UI textures and the window backbuffer.
enum class TextureGroup {
    Other,
    Atlas,
    Output,
    GBuffer,
    Lighting,
    Shadows,
    Bloom,
    UI,
    Palette,
    Count
};
inline constexpr std::array<const char*, static_cast<std::size_t>(TextureGroup::Count)>
    kTextureGroups{"Other",   "Atlas", "Output", "G-buffer", "Lighting",
                   "Shadows", "Bloom", "UI",     "Palette"};

struct TextureAllocation {
    TextureGroup group;
    std::string label;
    glm::ivec3 extent; // width, height, layers or depth
    std::uint64_t bytes;
};

struct TextureMemory {
    bool enabled = false;
    std::uint64_t current = 0;
    std::uint64_t peak = 0;
    std::array<std::uint64_t, kTextureGroups.size()> byGroup{};
    std::map<std::uint32_t, TextureAllocation> live;
};

// Same single GL context and thread as the gfx handle counts. Changing mode
// requires no live textures. Resetting the peak leaves live allocations intact.
const TextureMemory& textureMemory();
bool setTextureTracking(bool enabled);
void resetTexturePeak();

namespace detail {
void forgetTexture(std::uint32_t id);
}
} // namespace obskur::gfx
