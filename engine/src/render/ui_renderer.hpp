#pragma once

// Draws the game UI (ARCHITECTURE.md §12, §9.12, roadmap M9.3): a ui::DrawList into the
// low-resolution UI target, the same W×H as the view and cleared to transparent every frame.
// Quads are unlit and drawn in list order, one instanced draw per run of quads that share a
// texture; texels are fetched with integer maths, so the UI stays on the pixel grid. Output then
// lays the target over the window at the world's integer scale, without the smooth camera's
// offset (Output::overlay).

#include "gfx/buffer.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "sim/assets/image.hpp"
#include "ui/draw_list.hpp"

#include <glm/vec2.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::render {

class UiRenderer {
public:
    // Builds the program and the white texture. Needs a current GL 3.3 context.
    static std::unique_ptr<UiRenderer> create(std::string* error);

    // Uploads an image (straight alpha) as a UI texture.
    ui::TextureId addTexture(const assets::Image& image, std::string_view label = "ui texture");
    // Replaces a texture's texels (for hot reload).
    void updateTexture(ui::TextureId id, const assets::Image& image);
    glm::ivec2 textureSize(ui::TextureId id) const;

    // Draws the list into the target (made `size`), cleared to transparent first.
    void render(const ui::DrawList& list, glm::ivec2 size);

    // The target, premultiplied alpha.
    const gfx::Texture& target() const { return colour_; }
    // Reads the target back: RGBA8 premultiplied, rows top to bottom.
    assets::Image readTarget() const;
    // Instanced draws in the last render().
    int lastDraws() const { return lastDraws_; }

private:
    UiRenderer() = default;

    gfx::Program program_;
    gfx::VertexArray vao_;
    gfx::Buffer instances_;
    std::vector<gfx::Texture> textures_; // [0] is white
    gfx::Texture colour_;
    gfx::Framebuffer target_;
    int lastDraws_ = 0;
};

} // namespace obskur::render
