#pragma once

// The F1 debug overlay (ARCHITECTURE.md §17, D10). Part of obskur_editor, which exists only in
// builds with OBSKUR_EDITOR (the dev presets); release builds contain no ImGui code at all.

#include "core/frame_stats.hpp"
#include "render/atlas_packer.hpp"
#include "render/camera.hpp"
#include "render/output_scale.hpp"
#include "sim/scene/environment.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

union SDL_Event;
struct ImGuiContext;

namespace obskur::platform {
class Window;
}

namespace obskur::editor {

// GL resource and state numbers from gfx (M1.1), copied in by the engine.
struct GfxOverlayInfo {
    std::size_t buffers = 0;
    std::size_t vertexArrays = 0;
    std::size_t textures = 0;
    std::size_t framebuffers = 0;
    std::size_t programs = 0;
    std::uint64_t stateIssued = 0;  // state changes that reached GL this frame
    std::uint64_t stateSkipped = 0; // redundant ones the state cache dropped
    bool debugOutput = false;       // KHR_debug callback installed
    std::uint64_t glErrors = 0;     // errors it has reported
};

// The low-resolution target and its upscale (M1.2).
struct OutputOverlayInfo {
    render::OutputLayout layout{};
    glm::ivec2 base{0, 0};   // RenderDesc::resolution
    glm::ivec2 window{0, 0}; // window size in device pixels
    // The engine's scale mode; the overlay's selector writes a new choice here. Null hides the
    // selector.
    ScaleMode* scaleMode = nullptr;
};

// The camera (M1.5): position, how it snapped, and a mode selector.
struct CameraOverlayInfo {
    glm::vec2 position{0.0f, 0.0f};
    render::CameraView view{};
    // The engine's camera mode; the overlay's selector writes a new choice here. Null hides the
    // selector.
    CameraMode* mode = nullptr;
};

// The quad batcher (M1.4): the last game frame's sprites, quads and draw calls.
struct BatcherOverlayInfo {
    std::size_t sprites = 0;
    std::size_t culled = 0;
    std::size_t quads = 0;
    std::uint64_t drawCalls = 0;
    std::size_t instanceCapacity = 0;
    std::uint64_t instanceGrowths = 0;
    std::size_t overlayQuads = 0; // of quads, those in the overlay layer (M2.2)
    std::size_t translucentQuads = 0; // drawn by the translucent pass (M5.6)
    std::size_t particles = 0; // particle quads extracted (M8.1)
    std::size_t terrainChunks = 0; // terrain chunks and quads drawn (M2.3)
    std::size_t terrainQuads = 0;
    float nearMin = 0.0f; // the frame's depth range in nearness (§4.3, M2.2)
    float nearMax = 0.0f;
};

// A line or label of the physics debug draw, already in window device pixels (top-left origin,
// y down). colour is 0xAABBGGRR, as ImGui packs it.
struct OverlayLine {
    glm::vec2 a{0.0f, 0.0f};
    glm::vec2 b{0.0f, 0.0f};
    std::uint32_t colour = 0xffffffffu;
};
struct OverlayLabel {
    glm::vec2 at{0.0f, 0.0f};
    std::string_view text;
    std::uint32_t colour = 0xffffffffu;
};

// The physics panel (M3.8, §17): counts, a toggle for the debug draw and its lines.
struct PhysicsOverlayInfo {
    std::size_t bodies = 0;
    std::size_t triggers = 0;
    std::size_t wallShapes = 0;
    // The engine's switch for the debug draw; the overlay's checkbox writes it. Null hides it.
    bool* draw = nullptr;
    std::span<const OverlayLine> lines;
    std::span<const OverlayLabel> labels;
};

// A render pass row of the Render panel (M5.8): the overlay's checkbox writes enabled, and the
// engine applies it after the frame.
struct RenderPassRow {
    std::string_view name;
    bool enabled = true;
    double gpuMs = -1.0; // negative until measured
};

// The Render panel (§9.12, §17): the passes with their GPU times and toggles, and the buffer
// view selector, which writes the view's index into *view (render::DebugView).
struct RenderOverlayInfo {
    std::span<RenderPassRow> passes;
    int* view = nullptr; // null hides the selector
    std::string_view problem; // why the last toggle was refused; empty hides it
    std::size_t lights = 0;
    std::size_t lightSprites = 0;
};

// The Environment panel (§17, roadmap M7.3): edits the scene's environment in place. The
// "Save preset" button writes environmentToJson into *savedJson for the engine to store.
struct EnvironmentOverlayInfo {
    scene::Environment* environment = nullptr; // null hides the panel and its checkbox
    bool* open = nullptr; // the stats window's "Environment panel" checkbox; closed at start
    std::string* savedJson = nullptr;
};

// What the overlay shows for one frame. Plain data that the engine fills in, so the editor
// reads engine state without the engine knowing about ImGui (§5.2).
struct OverlayFrame {
    const FrameStats* stats = nullptr; // frame times and fixed steps per frame
    std::uint64_t totalSteps = 0; // fixed steps since start
    double fixedDt = 0.0; // seconds per fixed step
    double timeScale = 1.0;
    double alpha = 0.0; // interpolation alpha of the frame being drawn
    GfxOverlayInfo gfx{};
    OutputOverlayInfo output{};
    CameraOverlayInfo camera{};
    render::AtlasStats atlas{}; // the albedo atlas pages (M1.3)
    BatcherOverlayInfo batcher{};
    PhysicsOverlayInfo physics{};
    RenderOverlayInfo render{};
    EnvironmentOverlayInfo environment{};
    std::string_view note; // the game's line (Engine::setOverlayNote); empty hides it
};

// Owns a Dear ImGui context with the SDL3 + OpenGL3 backends, bound to one window. ImGui draws
// at the window's native resolution, over the finished game frame (§9.5 pass 13).
class DebugOverlay {
public:
    // The window's GL context must be current and glad loaded. Returns nullptr and logs the
    // reason on failure.
    static std::unique_ptr<DebugOverlay> create(const platform::Window& window);
    ~DebugOverlay();

    DebugOverlay(const DebugOverlay&) = delete;
    DebugOverlay& operator=(const DebugOverlay&) = delete;

    // Feeds one SDL event to ImGui. F1 toggles the overlay. Returns true when the event is the
    // overlay's (F1, or input ImGui wants while visible), so the game should ignore it.
    bool handleEvent(const SDL_Event& event);

    bool visible() const { return visible_; }
    void setVisible(bool visible);

    // Draws the overlay into the current framebuffer when it is visible; does nothing
    // otherwise. Call after the game frame is rendered and before the buffer swap.
    void render(const OverlayFrame& frame);

    // Frames the overlay has drawn since it was created (for tests).
    std::uint64_t renderedFrames() const { return renderedFrames_; }

private:
    DebugOverlay() = default;

    ImGuiContext* context_ = nullptr;
    bool platformInit_ = false;
    bool rendererInit_ = false;
    bool visible_ = false;
    std::uint64_t renderedFrames_ = 0;
};

} // namespace obskur::editor
