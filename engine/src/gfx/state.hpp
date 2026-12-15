#pragma once

// The GL state cache (ARCHITECTURE.md §6.2 rule 4, §6.4). gfx code changes bindings and fixed-
// function state only through these functions, which skip calls that would set what is already
// set. Code that changes GL state behind the cache's back (Dear ImGui's backend) must be followed
// by invalidate(), which makes the next call of every setter reach GL again.

#include "gfx/handle.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <optional>

namespace obskur::gfx {

struct IRect {
    glm::ivec2 pos{0, 0}; // bottom-left corner in framebuffer pixels (GL convention)
    glm::ivec2 size{0, 0};

    bool operator==(const IRect&) const = default;
};

enum class BlendMode : std::uint8_t {
    Off,
    Alpha,         // src·a + dst·(1 − a)
    Premultiplied, // src + dst·(1 − a)
    Additive,      // src·a + dst
    Min,           // min(src, dst), per channel
    Max,           // max(src, dst), per channel
};

enum class DepthFunc : std::uint8_t { Less, LessEqual, Equal, GreaterEqual, Greater, Always };

enum class TextureTarget : std::uint8_t { Tex2D, Tex2DArray, Tex3D };

// Texture units the cache tracks; GL 3.3 guarantees 16 for the fragment stage.
inline constexpr std::uint32_t kMaxTextureUnits = 16;
// Uniform buffer binding points the cache tracks (GL 3.3 guarantees 36 combined).
inline constexpr std::uint32_t kMaxUniformBindings = 16;

// How many state changes reached GL and how many the cache skipped as redundant.
struct StateCounters {
    std::uint64_t issued = 0;
    std::uint64_t skipped = 0;
};

namespace state {

// Forgets all cached state, so every setter issues its GL call next time. gfx::init calls it
// for each new context.
void invalidate();

void bindProgram(std::uint32_t program);
void bindVertexArray(std::uint32_t vao);
void bindArrayBuffer(std::uint32_t buffer);
void bindUniformBuffer(std::uint32_t binding, std::uint32_t buffer);
void bindTexture(std::uint32_t unit, TextureTarget target, std::uint32_t texture);
// Binds the framebuffer for both drawing and reading; 0 is the window.
void bindFramebuffer(std::uint32_t framebuffer);
void bindDrawFramebuffer(std::uint32_t framebuffer);
void bindReadFramebuffer(std::uint32_t framebuffer);

void setViewport(const IRect& rect);
// nullopt disables the scissor test.
void setScissor(const std::optional<IRect>& rect);
void setClearColor(const glm::vec4& color);
void setBlend(BlendMode mode);
void setDepthTest(bool enabled);
void setDepthWrite(bool enabled);
void setDepthFunc(DepthFunc func);
void setPackAlignment(int alignment);
void setUnpackAlignment(int alignment);

// Called when a GL object is deleted: drops every binding of it, since GL unbinds it and a new
// object may get the same name.
void forget(ObjectKind kind, std::uint32_t id);

StateCounters counters();
void resetCounters();

} // namespace state
} // namespace obskur::gfx
