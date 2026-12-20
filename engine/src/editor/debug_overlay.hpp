#pragma once
#include "editor/actor_panel.hpp"
#include "editor/effect_editor.hpp"
#include "editor/quest_panel.hpp"
#include "editor/record_panel.hpp"
#include "editor/world_workspace.hpp"
#include <functional>

// The F1 debug overlay (ARCHITECTURE.md §17, D10). Part of obskur_editor, which exists only in
// builds with OBSKUR_EDITOR (the dev presets); release builds contain no ImGui code at all.

#include "core/frame_stats.hpp"
#include "core/log.hpp"
#include "render/atlas_packer.hpp"
#include "render/camera.hpp"
#include "render/output_scale.hpp"
#include "sim/data/record_db.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/inspect.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

union SDL_Event;
struct ImGuiContext;

namespace obskur::platform {
class Window;
}

namespace obskur::anim {
struct Animator;
struct SpriteSheet;
class GraphPlayer;
} // namespace obskur::anim

namespace obskur::ui {
struct Theme;
}
namespace obskur::render {
class UiRenderer;
}

namespace obskur::editor {
struct HudEditor;
struct TimelineEditor;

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
    std::string_view selectedBody; // the selection's Body state; empty hides it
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
    bool* save = nullptr; // set by "Save preset": the engine writes the preset file (M10.2)
    std::string_view path; // the preset file it writes
    std::function<std::vector<std::string>()> presets;
    std::string* load = nullptr; // requested virtual path, consumed after drawing
    std::string_view message;
};

// The Viewport panel (§17, roadmap M10.1): the game's low-resolution target as a texture at an
// integer scale. A click writes the framebuffer pixel under it into *clicked for the engine to
// pick; the selection's outline and name come back the next frame.
struct ViewportOverlayInfo {
    bool* open = nullptr; // the stats window's checkbox; null hides the panel
    std::uint32_t texture = 0; // GL texture name of the target
    glm::ivec2 textureSize{0, 0};
    glm::ivec2 viewPos{0, 0}; // the part of the target that is the view (inside the margin)
    glm::ivec2 viewSize{0, 0};
    std::optional<glm::ivec2>* clicked = nullptr;
    // The selected entity's quads, in framebuffer pixels (x, y, w, h), and its description.
    std::span<const glm::ivec4> selection;
    std::string_view selectionText;
};

// The Console panel (§17, M10.1): the log history with level and text filters.
struct ConsoleOverlayInfo {
    bool* open = nullptr; // null hides the panel
    // The Lua line (M10.6), shown when set: an entered line is appended for the engine to run.
    std::vector<std::string>* luaLines = nullptr;
};

// The Entities panel (§17, M10.2): the scene's entities that pass the filter, a selection,
// spawning from a prefab file and deleting. The panel writes requests; the engine carries them
// out after the frame.
inline constexpr std::uint32_t kNoEntity = 0xffffffffu;
struct EntityRow {
    std::uint32_t id = kNoEntity; // entt::to_integral
    std::string label;
};
struct EntitiesOverlayInfo {
    bool* open = nullptr; // null hides the panel
    std::span<const EntityRow> rows;
    std::size_t total = 0; // entities before the filter
    std::string* filter = nullptr;
    std::uint32_t selected = kNoEntity;
    std::uint32_t* select = nullptr; // written with the clicked row's id
    std::uint32_t* destroy = nullptr; // written with the entity to delete
    std::string* prefabPath = nullptr; // the spawn box's text
    bool* spawn = nullptr; // set when Spawn is pressed
    std::string_view message; // the last spawn's or save's result
};

// One field edit from the Inspector, applied by the engine through scene::setField.
struct FieldEdit {
    std::string component;
    std::string field;
    scene::FieldValue value;
};

// The Inspector panel (§17, M10.2): the selected entity's components, every field editable
// through meta; changes apply live. "Save prefab" writes the entity to prefabPath.
struct OutfitView;
struct InspectorOverlayInfo {
    const anim::Animator* animator = nullptr;
    const anim::SpriteSheet* sheet = nullptr;
    const anim::GraphPlayer* graph = nullptr;
    const OutfitView* outfit = nullptr;
    std::string_view prefs{};
    bool* open = nullptr; // null hides the panel
    std::string_view title; // the entity's label; empty when nothing is selected
    std::span<const scene::InspectedComponent> components;
    std::vector<FieldEdit>* edits = nullptr;
    std::string* prefabPath = nullptr;
    bool* save = nullptr;
};

// The Profiler panel (§17, M10.3): the fixed-step phases and their systems, last step's times.
struct TimingRow {
    std::string name;
    double milliseconds = 0.0;
    bool phase = true; // a phase, or one of its systems (indented under it)
};

// The Lights panel (§17, M10.3): every Light, its kind and reach; mute and solo; gizmos.
struct LightRow {
    std::uint32_t id = kNoEntity;
    std::string label;
    std::string kind;
    float radius = 0.0f;
    float intensity = 0.0f;
    bool enabled = true;
};
struct LightsOverlayInfo {
    std::span<const LightRow> rows;
    std::uint32_t solo = kNoEntity; // the soloed light, if any
    std::uint32_t* mute = nullptr; // written with a light to toggle
    std::uint32_t* soloToggle = nullptr; // written with a light to solo (again: unsolo)
    std::uint32_t* select = nullptr;
    bool* gizmos = nullptr; // the radii drawn over the frame
};

// The Assets panel (§17, M10.3): live assets with their type, state and references; reload;
// the failed ones listed first as the missing-asset report.
struct AssetRow {
    std::uint32_t id = 0;
    std::string path;
    std::string_view kind;
    std::string_view state;
    std::uint32_t refs = 0;
    bool reloadable = false;
    bool failed = false;
};
struct AssetsOverlayInfo {
    std::span<const AssetRow> rows;
    std::size_t pending = 0;
    std::string* filter = nullptr;
    std::uint32_t* reload = nullptr; // written with an asset to reload
};

// The Database panel (§17, M11.5) edits records through the engine's RecordDb directly; null
// when no record type is registered.
struct DatabaseOverlayInfo {
    bool* open = nullptr;
    data::RecordDb* db = nullptr;
};

// Which panels are open; the stats window's checkboxes write them. Null hides a checkbox.
struct PanelSwitches {
    bool* profiler = nullptr;
    bool* render = nullptr;
    bool* physics = nullptr;
    bool* lights = nullptr;
    bool* assets = nullptr;
    bool* database = nullptr;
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
    ViewportOverlayInfo viewport{};
    WorldView world{};
    const ui::Theme* hudTheme = nullptr;
    const render::UiRenderer* uiRenderer = nullptr;
    ConsoleOverlayInfo console{};
    EntitiesOverlayInfo entities{};
    InspectorOverlayInfo inspector{};
    PanelSwitches panels{};
    std::span<const TimingRow> timings;
    LightsOverlayInfo lights{};
    AssetsOverlayInfo assets{};
    DatabaseOverlayInfo database{};
    std::function<void()> rpgTools{};
    std::function<std::string(std::string_view)> playTimeline{};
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

    bool previewRunning();
    bool visible() const { return visible_; }
    void setVisible(bool visible);

    // Draws the overlay into the current framebuffer when it is visible; does nothing
    // otherwise. Call after the game frame is rendered and before the buffer swap.
    void render(const OverlayFrame& frame);

    // Frames the overlay has drawn since it was created (for tests).
    std::uint64_t renderedFrames() const { return renderedFrames_; }
    // Whether a window (a panel) with this title was drawn in the last frame (for tests).
    bool windowDrawn(std::string_view title) const;
    bool hudEditorOpen() const { return showHud_; }

private:
    DebugOverlay() = default;
    EffectEditor effects_;

    ImGuiContext* context_ = nullptr;
    bool platformInit_ = false;
    bool rendererInit_ = false;
    bool visible_ = false;
    bool showRpg_ = false;
    bool showWorld_ = false;
    bool showHud_ = false;
    bool showTimeline_ = false;
    std::shared_ptr<TimelineEditor> timelineEditor_;
    std::shared_ptr<HudEditor> hudEditor_;
    std::shared_ptr<WorldWorkspace> workspace_;
    std::uint64_t renderedFrames_ = 0;
    // The Console's state: its filter, the text box and the messages it has read so far.
    void drawConsole(const ConsoleOverlayInfo& info);
    log::Filter consoleFilter_;
    std::string consoleText_ = std::string(128, '\0');
    std::string consoleLua_ = std::string(256, '\0'); // the Lua line (M10.6)
    std::vector<log::Entry> consoleEntries_;
    std::uint64_t consoleSeq_ = 0;
    bool consoleFollow_ = true;
    // The Database panel's state: the type and record shown, the search, the new id and the
    // last edit's problem.
    void drawDatabase(const DatabaseOverlayInfo& info, const InspectorOverlayInfo& inspector,
                      const assets::Vfs* files);
    QuestPanel questPanel_;
    ActorPanel actorPanel_;
    RecordPanel database_;
    bool layoutDone_ = false; // the default dock layout is built on the first frame
};

} // namespace obskur::editor
