#pragma once

#include <obskur/app.hpp>

#include "app/cutscene.hpp"
#include "app/dialogue.hpp"
#include "app/game_flow.hpp"
#include "app/minimap.hpp"
#include "app/playtest.hpp"
#include "app/rpg_hud.hpp"
#include "app/settings.hpp"
#include "audio/audio_engine.hpp"
#include "audio/audio_system.hpp"
#include "audio/soundscape.hpp"
#include "core/arena.hpp"
#include "core/clock.hpp"
#include "core/frame_stats.hpp"
#include "core/loop.hpp"
#include "core/projection.hpp"
#include "gfx/timer.hpp"
#include "platform/input_events.hpp"
#include "platform/window.hpp"
#include "render/atlas_packer.hpp"
#include "render/camera.hpp"
#include "render/gbuffer.hpp"
#include "render/grading.hpp"
#include "render/heightfield.hpp"
#include "render/output_scale.hpp"
#include "render/palette.hpp"
#include "render/physics_debug.hpp"
#include "render/pick.hpp"
#include "render/pipeline.hpp"
#include "render/quad.hpp"
#include "render/quality.hpp"
#include "render/terrain.hpp"
#include "render/ui_renderer.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/assets/image.hpp"
#include "sim/data/record_db.hpp"
#include "sim/data/strings.hpp"
#include "sim/input/devices.hpp"
#include "sim/input/recording.hpp"
#include "sim/scene/audio_source.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tiled_map.hpp"
#include "ui/draw_list.hpp"
#include "ui/screen.hpp"
#include "ui/theme.hpp"

#include <glm/ext/vector_uint4_sized.hpp>

#include <filesystem>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

union SDL_Event;

namespace obskur::script {
class ScriptHost;
}

namespace obskur {
namespace rpg {
struct Damaged;
struct ProjectCombat;
class SkillTree;
class Reputation;
class Crafting;
struct ProjectActors;
struct ProjectRuntime;
} // namespace rpg

namespace editor {
class DebugOverlay;
struct OverlayLine;
struct OverlayLabel;
} // namespace editor
namespace render {
class Atlas;
class GBuffer;
struct PointLight;
class Output;
class QuadBatcher;
struct QuadView;
} // namespace render

struct EngineOptions {
    bool hidden = false;      // create the window hidden (CI, render tests)
    bool verifyClear = false; // read back the first rendered frame and check the clear colour
    bool captureFrames = false; // read back each frame: lastTarget(), lastFrame() (render tests)
    bool showOverlay = false;   // start with the F1 debug overlay shown (dev builds only)
    // Open an audio output device (§11, M9.1); false (--mute), or a hidden window, opens none:
    // the sources still start and stop, but nothing is mixed or heard.
    bool audio = true;
    // Overrides AppDesc::render.scaleMode (--scale-mode).
    std::optional<ScaleMode> scaleMode = std::nullopt;
    // Overrides AppDesc::render.cameraMode (--camera-mode).
    std::optional<CameraMode> cameraMode = std::nullopt;
    // Where settings.json and bindings.json live (M9.7). Empty: SDL's preference path for the
    // app, except for hidden windows (CI, tests), which keep settings in memory only.
    std::string prefPath{};
    render::Quality quality{};
};

// A solid rectangle drawn right after the clear. Placeholder content for the sandbox and the
// render tests until the sprite renderer exists (M1). pos is the top-left corner in world pixels
// and size the extent, both with y pointing down; with the camera at (0, 0) in pixel mode, world
// pixels are low-resolution target pixels.
struct DebugRect {
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

// An atlas region drawn after the debug rectangles, one texel per pixel, through the quad
// batcher (M1.4). Placeholder content for the sandbox, the demos and the render tests until
// extraction builds the render list from the scene (§9.2, M3). pos is the top-left corner in
// projected world pixels (x − y, (x + y)/2 − z) with y pointing down (the camera maps them to the
// target, see Camera); flip takes render::Flip bits; tint multiplies every texel (white: copied
// exactly).
//
// Depth (§4.3, roadmap M2.2): plane is the quad's nearness plane and kind its surface kind;
// uprights (billboards and faces) get the foot-tie bias ε, and depthBias is added on top (positive
// = nearer). The default, a zero plane, gives every such sprite the same nearness, so they keep
// painter's order. The overlay layer tests depth without writing it and draws after the opaques.
struct DebugSprite {
    glm::ivec2 pos{0, 0};
    render::AtlasRegion region{};
    std::uint8_t flip = render::FlipNone;
    glm::u8vec4 tint{255, 255, 255, 255};
    NearnessPlane plane{};
    render::SurfaceKind kind = render::SurfaceKind::Flat;
    float depthBias = 0.0f;
    render::Layer layer = render::Layer::Opaque;
    // Reads a per-texel depth offset from the atlas material array (§4.6, Atlas::setMaterial).
    bool depthOffset = false;
    float emissiveStrength = 1.0f; // as Sprite::emissiveStrength (M7.6)
};

// A billboard standing on `foot` (§4.1: the foot point; pivot is the texel on it), with the
// billboard plane of the snapped foot row (§4.7).
DebugSprite billboardSprite(glm::vec3 foot, glm::ivec2 pivot, const render::AtlasRegion& region);
// A flat sprite (floor, rug, cliff top) at height z, with its image's top-left corner at the
// projected pixel pos. In isometric a flat surface is a diamond drawn inside a rectangle with
// transparent corners (§4.2).
DebugSprite flatSprite(glm::ivec2 pos, float z, const render::AtlasRegion& region);
// A south- (normal +y, at y = y0) or east-facing (normal +x, at x = x0) upright surface, such
// as a wall or cliff face drawn in projection, with its image's top-left corner at pos.
DebugSprite southFaceSprite(glm::ivec2 pos, float y0, const render::AtlasRegion& region);
DebugSprite eastFaceSprite(glm::ivec2 pos, float x0, const render::AtlasRegion& region);

// A block prop (§4.6, render/block_prop.hpp): a box with footprint (w, d, h) whose north-west
// bottom corner is `corner`, drawn as three sprites from the regions of its split image: the top
// (flat at z + h), the south face (at y + d) and the east face (at x + w). corner.x + corner.y
// should be even, so the box's vertices fall on whole pixels.
std::array<DebugSprite, 3> blockProp(glm::vec3 corner, glm::ivec3 footprint,
                                     const render::AtlasRegion& top,
                                     const render::AtlasRegion& south,
                                     const render::AtlasRegion& east);

// The 2D camera (§4.7). position is the projected world point at the view's centre, in world
// pixels with y pointing down (render::cameraTopLeft gives the corner); mode chooses how it meets
// the pixel grid. A change takes effect from the next rendered frame. While the scene's camera
// follows an entity (Scene::camera()), the engine overwrites position every frame with the
// rig's interpolated position (§9.2).
struct Camera {
    glm::vec2 position{0.0f, 0.0f};
    CameraMode mode = CameraMode::Pixel;
};

// Numbers from the last rendered game frame (the low-resolution target, before the upscale).
struct RenderStats {
    std::size_t sprites = 0; // debug sprites and scene sprites submitted
    std::size_t culled = 0; // of those, entirely outside the target
    std::size_t sceneSprites = 0; // of sprites, those extracted from the scene
    std::size_t particles = 0; // particle quads extracted (M8.1)
    std::size_t quads = 0; // instances the batcher drew
    std::uint64_t drawCalls = 0; // draw calls into the target (all passes so far)
    std::size_t instanceCapacity = 0; // instances the batcher's GPU buffer holds
    std::uint64_t instanceGrowths = 0; // times that buffer grew, since start
    std::size_t overlayQuads = 0; // of quads, those drawn in the overlay layer (§4.6)
    std::size_t translucentQuads = 0; // drawn by the translucent pass (§9.9)
    std::size_t reflectionQuads = 0; // drawn by the reflection pass (M8.5)
    std::size_t terrainChunks = 0; // terrain chunks drawn (§10.4)
    std::size_t terrainQuads = 0; // terrain quads drawn
    std::size_t lights = 0; // point and spot lights drawn, with emitter slices (§9.7)
    std::size_t lightSprites = 0; // light sprites drawn (§9.7)
    std::size_t blobShadows = 0; // blob shadows drawn (§9.8)
    std::size_t silhouettes = 0; // silhouette shadows drawn (§9.8)
    std::size_t occluders = 0; // occluders stamped into the shadow heightfield (§9.8)
};

// The engine facade (ARCHITECTURE.md §6.1, §7.1): owns the window, the clock and the
// fixed-step loop, and drives simulation and rendering once per displayed frame.
class Engine {
public:
    // Creates the window and GL context. SDL video must be initialised. Returns nullptr and
    // logs the reason on failure.
    static std::unique_ptr<Engine> create(const AppDesc& desc, const EngineOptions& options);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // A start hook that cannot finish calls failStartup() after logging the reason.
    // The host checks this before entering the frame loop.
    void failStartup() { desc_.startupFailed = true; }
    bool startupFailed() const { return desc_.startupFailed; }

    // One displayed frame: measures real time, runs the fixed steps it covers, renders with
    // the interpolation alpha and presents. Returns false if a frame check failed.
    bool tick();

    // Advances exactly n fixed steps, renders once and presents, independent of real time.
    // Rendering uses alpha = 1, the state right after the last step, so the image depends only
    // on n. Tests and replays use it.
    bool step(int n);

    // Feeds one SDL event to the engine. In dev builds the editor sees it first: F1 toggles the
    // debug overlay. Events the editor does not take reach the input devices, which the scene's
    // input latches once per fixed step (§7.6). Returns true when the editor consumed the event,
    // so the game should ignore it.
    bool handleEvent(const SDL_Event& event);

    // The F1 debug overlay (§17): FPS, a frame-time graph and fixed steps per frame. Builds
    // without OBSKUR_EDITOR have no overlay: it is never visible and setOverlayVisible does
    // nothing.
    bool overlayVisible() const;
    void setOverlayVisible(bool visible);
    // The overlay's physics debug draw (§17 Physics panel): shapes with their z-spans over the
    // frame, while the overlay is visible. Off at start; the overlay has a checkbox for it.
    bool physicsDebugDraw() const { return drawPhysics_; }
    void setPhysicsDebugDraw(bool draw) { drawPhysics_ = draw; }
    // Lines the physics debug draw drew in the last overlay frame (for tests).
    std::size_t physicsDebugLines() const { return physicsDraw_.lines.size(); }
    // Frames the overlay has drawn; always 0 without OBSKUR_EDITOR.
    std::uint64_t overlayFrameCount() const;
    // Whether the editor drew a panel with this title in its last frame; false without
    // OBSKUR_EDITOR.
    bool editorPanelDrawn(std::string_view title) const;
    // Opens or closes the editor's Viewport and Console panels (M10.1); the overlay's checkboxes
    // do the same.
    void setEditorPanels(bool viewport, bool console, bool entities = false,
                         bool inspector = false) {
        viewportPanel_ = viewport;
        consolePanel_ = console;
        entitiesPanel_ = entities;
        inspectorPanel_ = inspector;
    }

    // Real time and fixed steps of the most recent frames.
    const FrameStats& frameStats() const { return frameStats_; }

    // The world (§7.5): its systems run once per fixed step (Scene::step), and extraction draws
    // its Sprite components every frame (§9.2), interpolated with the frame's alpha.
#if OBSKUR_EDITOR
    void startCapture();
    bool replayCapture(const std::filesystem::path& path);
    bool writeReport(const std::filesystem::path& path);
    bool replayFailed() const { return playtest_.verification == Playtest::Verification::Failed; }
    bool replayMatched() const { return playtest_.verification == Playtest::Verification::Matched; }
    void requestReport() { playtest_.report = true; }
    void captureStep();
#endif
    void startFlow(const GameManifest& manifest) {
        flow_ = std::make_unique<GameFlow>(*this, manifest);
    }
    bool hasFlow() const { return bool(flow_); }
    // Empty selects the original shared slots. Named profiles isolate disk and quick saves.
    bool setSaveProfile(std::string_view id);
    const std::string& saveProfile() const { return saveProfile_; }
    std::string savePrefix() const;
    // Game-defined label for dispatching a script continuation after a portable restore.
    void setScriptResume(std::string marker);
    std::string scriptResume() const { return world_.text("campaign.resume"); }
    std::string saveData();
    bool restoreData(std::string_view bytes);
    bool saveSlot(std::string_view slot);
    bool loadSlot(std::string_view slot);
    void saveScreen(bool load);
    void enableAutosave(bool enabled) { autosave_ = enabled; }
    bool openShop(std::string_view id, entt::entity actor);
    void updateSchedules(bool arrival);
    CutsceneDirector& cutscene() { return cutscene_; }
    scene::Scene& scene() { return *scene_; }
    const scene::Scene& scene() const { return *scene_; }
    // Replaces the scene, for example to restart a demo. The old one is destroyed.
    void setScene(std::unique_ptr<scene::Scene> scene) {
        cancelPreparedTravel();
        cutscene_.command("end", entt::null, "", 0, 0, 0);
#if OBSKUR_EDITOR
        playtest_.restoreQuick = {};
#endif
        if (projectCombat_) {
            hud_.abilities = nullptr;
            hud_.boss = {};
            projectCombat_.reset();
        }
        projectSystems_ = {};
        skills_.reset();
        reputation_.reset();
        crafting_.reset();
        standingsChanged_ = false;
        if (dialogue_) dialogue_->detachScene();
        if (quests_) quests_->detach();
        if (audioSystem_) audioSystem_->clear();
        if (soundscape_) soundscape_->clear();
        detachScripts();
        scene_ = std::move(scene);
        attachCombatFeedback();
#if OBSKUR_EDITOR
        scene_->events().sink<rpg::Damaged>().connect<&Playtest::onDamage>(playtest_);
#endif
        scene_->setAssets(assets_.get());
        scene_->input().setBindings(bindings_);
        attachScripts();
        if (dialogue_) dialogue_->attachScene();
        if (quests_) quests_->attach(*scene_);
    }

    // Lua scripting (§14, roadmap M10.4): the Script components of the current scene run
    // through this host. Null in builds without OBSKUR_SCRIPTING.
    script::ScriptHost* scripts() { return scripts_.get(); }
    // The world state (§15.1, roadmap M11.3): flags, variables, counters, the world clock and
    // per-map deltas. loadMap applies the map's deltas (removals, changed fields, persistent
    // spawns) after spawning its objects; the clock runs with the world's fixed steps.
    rpg::WorldState& world() { return world_; }
    const rpg::WorldState& world() const { return world_; }
    // Runs a line of Lua as the Console panel's Lua line does (M10.6): logs it, then its values
    // or its error. False on an error (or without OBSKUR_SCRIPTING).
    bool runConsoleLine(std::string_view line);
    // String tables (§15.13, roadmap M11.4): every strings/*.csv (and cooked locale) in the
    // asset folders, loaded at start and on hot reload. tr() and @key text read this table.
    // setLocale switches the language at once (and the UI font, when the locale names one) and
    // keeps it in the settings; false for a locale no table has.
    // Game data records (§15.2, roadmap M11.2): a game registers its record types here and
    // loads them (records().load(assets().vfs())); pollHotReload reloads changed files. The
    // Database panel (M11.5) edits them through recordDb(), made on first use, which saves new
    // files under the last mounted folder (the project).
    data::Records& records() { return records_; }
    data::RecordDb& recordDb();
    data::Strings& strings() {
        syncStrings();
        return strings_;
    }
    const data::Strings& strings() const { return strings_; }
    bool setLocale(std::string_view locale);

    // Settings and bindings (M9.7). settings() are the ones in effect; setSettings applies them
    // (bus volumes, scale mode, fullscreen, vsync). setBindings gives every scene the bindings.
    // saveSettings writes both to the preference path; the Engine loads them when it starts.
    const Settings& settings() const { return settings_; }
    void setSettings(const Settings& s);
    const input::Bindings& bindings() const { return bindings_; }
    void setBindings(input::Bindings b);
    // The folder settings are kept in, ending in a separator; empty when they are not kept.
    const std::string& prefPath() const { return prefPath_; }
    bool saveSettings() const;
    // Reads settings.json and bindings.json if present and applies them. False if a file
    // exists but does not parse (it is then ignored, with a logged reason).
    bool loadSettings();
    // Audio (§11, roadmap M9.1): the miniaudio engine with its buses, or null when miniaudio
    // could not start. The scene's AudioSource components play through it each frame, heard at
    // the camera's focus.
    audio::AudioEngine* audio() { return audio_.get(); }
    // The zone-driven ambience, music, muffle and reverb (M9.2); null without audio.
    const audio::Soundscape* soundscape() const { return soundscape_.get(); }
    // Raw input devices (keyboard, mouse, gamepads) fed by handleEvent; tests and replays can
    // drive them directly.
    input::Devices& inputDevices() { return devices_; }

    // Input recording and replay (§18.2 "Replays", roadmap M3.9). While recording, the input
    // latched in every fixed step is appended to a recording of the scene's bindings. While a
    // recording plays, each fixed step takes its input from the next frame instead of the
    // devices (whose edges are still cleared), until the frames run out; then the devices take
    // over again. Recording a replay records the replayed input.
    void startRecording();
    bool recording() const { return recording_.has_value(); }
    // Stops and returns what was recorded (empty if nothing was).
    input::InputRecording stopRecording();
    void playRecording(input::InputRecording recording);
    bool replaying() const { return replay_.has_value(); }
    // Frames of the playing recording already used.
    std::size_t replayPosition() const { return replayNext_; }

    // A hash of the last frame's low-resolution target (FNV-1a over its RGBA bytes), with
    // EngineOptions::captureFrames; 0 without it.
    std::uint64_t lastTargetHash() const;

    // Sprite::image indexes this table of atlas regions. Every image asset loaded through
    // assets() is packed into the atlas when it is handed over (the magenta checker if it
    // failed) and stored at its handle's id, so `Sprite::image = handle.id()` draws it; the slot
    // is emptied when the last handle goes. Sprite sheets (anim::SpriteSheet) are packed the same
    // way, with their @normal / @depth layers in the material array; the Animator draws their
    // frames. Code that fills the table by hand should not also
    // load image assets, since both use the same indices.
    std::vector<render::AtlasRegion>& spriteImages() { return spriteImages_; }
    // Generated art (roadmap M7.6): adds `image` as an in-memory image asset named `name`, so
    // its slot never collides with loaded assets, with an optional emissive map (the image's
    // size), and returns the id for Sprite::image, LightSprite::image or Backdrop::image. The
    // engine keeps the asset for its lifetime. 0xFFFFFFFF if the atlas is full.
    // Native modules can use the same scene-bound services as the stock player.
    rpg::ProjectActors* projectActors();
    // Null unless the project enabled systems.skills. Reacquire after record reload.
    const rpg::SkillTree* skills() const { return skills_.get(); }
    const rpg::Crafting* crafting() const { return crafting_.get(); }
    const rpg::Reputation* reputation() const { return reputation_.get(); }
    // Campaign decision. Ordinary combat remains independent of standing.
    bool changeStanding(std::string_view faction, std::int64_t delta);
    // The stock RPG HUD (roadmap M12.9): resource bars and the ability bar of the first
    // player with stats, drawn while no screen is open. Off by default.
    // Installs the scene listeners once, after player control and before the title flow.
    void installProjectCombat(const rpg::ProjectRuntime& runtime);
    void setHud(HudDesc desc) { hud_ = std::move(desc); }
    const HudDesc& hud() const { return hud_; }
    // Read the project's optional hud.json. False selects the stock fallback.
    bool reloadHud();
    // What the HUD drew in the last frame (tests and demos).
    const HudReport& lastHud() const { return lastHud_; }

    std::uint32_t addSpriteImage(std::string_view name, assets::Image image,
                                 const assets::Image* emissive = nullptr);

    // The asset manager (§13.3, roadmap M4.1), with AppDesc::assets.folders mounted. The engine
    // hands finished loads over at the start of every frame (tick and step), before the fixed
    // steps run.
    assets::AssetManager& assets() { return *assets_; }

    // Called once per fixed step with dt, after the scene's step. Kept for tests and demos that
    // move debug content; game logic belongs in scene systems (§7.3).
    void setFixedUpdateHook(std::function<void(double)> hook) {
        fixedUpdateHook_ = std::move(hook);
    }

    // The game UI (§12, M9.3): drawn into the UI target every frame and laid over the world
    // pixel-locked to the screen. The list persists until the game clears or rebuilds it.
    ui::DrawList& ui() { return ui_; }
    // Uploads an image as a UI texture (0 is white).
    ui::TextureId uiTexture(const assets::Image& image);
    // Loads a font through the VFS: a BMFont text .fnt or a grid font .json, with its page image
    // relative to it. Fonts are cached by path; an empty face (and a logged reason) on failure.
    ui::FontFace uiFont(std::string_view path);
    // The engine's stock font (ui/pixel5x7.json), loaded on first use.
    ui::FontFace defaultUiFont() { return uiFont(kDefaultUiFont); }
    static constexpr std::string_view kDefaultUiFont = "ui/pixel5x7.json";
    // Loads a UI theme (ui/theme.hpp) through the VFS with its images and font (the stock font
    // when it names none). Empty, with a logged reason, on failure.
    std::optional<ui::Theme> loadUiTheme(std::string_view path);
    static constexpr std::string_view kDefaultUiTheme = "ui/theme.json";
    // Plays sounds (paths, e.g. UiStack::sounds()) once on the UI bus.
    void playUiSounds(std::span<const std::string> paths);
    // Plays a sound file (a virtual path) once on a bus; the bytes are cached by path.
    void playSound(std::string_view path, scene::AudioBus bus);
    // The line of dialogue a script's say() shows in a box along the bottom of the view (M10.5),
    // with its speaker's Name; empty text hides it.
    void setScriptLine(entt::entity speaker, std::string_view text);

    // Dialogue (§15.8, roadmap M14.2; app/dialogue.hpp): Ink sessions on the stock dialogue
    // screen, NPCs that talk when interacted with, and barks.
    DialogueDirector& dialogue() { return *dialogue_; }
    // Quests (§15.9, roadmap M14.3; rpg/quests/quests.hpp): tracked from the scene's events,
    // kept in the world state. The HUD shows the tracked one on the HUD.
    rpg::QuestTracker& quests() { return *quests_; }
    // Shows a line over an entity's head for a while (rpg::Bark), replacing any it has.
    void bark(entt::entity e, std::string_view text, float seconds = 3.0f);
    // An image file (a virtual path) as a UI icon covering the whole image, loaded once.
    std::optional<ui::Icon> uiImage(std::string_view path);
    const std::string& scriptLine() const { return scriptLine_; }

    // Menus (M9.6, §7.5): the screen stack over the world. Every fixed step, while it has a
    // screen, it reads the step's input (which the world then does not see), plays its theme's
    // sounds, and is drawn over the HUD. A screen with pausesWorld stops the scene (its steps,
    // physics, clock and tweens) while the UI, uiTweens() and transitions go on.
    ui::UiStack& uiStack() { return uiStack_; }
    // The theme the stack draws with; the stock theme is loaded on first use if none is set.
    void setUiTheme(ui::Theme theme) {
        uiTheme_ = std::move(theme);
        uiFontLocale_.clear();
        applyLocale();
    }
    const ui::Theme* uiTheme();
    // The active locale or theme face, with the stock font as fallback.
    ui::FontFace interfaceFont();
    ui::UiActions& uiActions() { return uiActions_; }
    // Tweens of plain values that run on fixed steps even while the world is paused.
    scene::Tweens& uiTweens() { return uiTweens_; }
    bool worldPaused() const { return uiStack_.worldPaused(); }

    // Scene transitions (M9.6): fade or dither out to a colour, run `midpoint` (switch the scene,
    // load a map, move the player) at the start of the next fixed step, and fade back in; or, for
    // Dissolve, keep a snapshot of the current frame, run midpoint, and dither-dissolve from the
    // snapshot to the new scene. Everything runs on fixed steps, so frames are reproducible.
    enum class TransitionKind { Fade, Dither, Dissolve };
    struct Transition {
        TransitionKind kind = TransitionKind::Fade;
        float seconds = 0.6f; // the whole transition, out and in
        glm::vec4 colour{0.0f, 0.0f, 0.0f, 1.0f};
    };
    void transition(const Transition& t, std::function<void(Engine&)> midpoint = {});
    bool transitioning() const { return transition_.active; }
    // How much the transition covers now, 0 to 1.
    float transitionAmount() const { return transition_.amount; }

    // A spawn point of the loaded map by name (Tiled objects of class Spawn), or nullopt.
    std::optional<glm::vec3> spawnPoint(std::string_view name) const;
    // Moves e to the named spawn point (no interpolated jump). False if there is none.
    bool placeAtSpawn(entt::entity e, std::string_view name);

    // Map travel (§15.10, roadmap M13.5; engine_travel.cpp). travel() loads `map` behind the
    // transition (nullopt: at once, within this call) and puts the party at `spawn` (empty:
    // the map's first spawn point): the player entities (PlayerControl, rpg::PlayerController)
    // and the Followers of any of them. The map left keeps its world-state deltas, the map
    // entered gets its own applied, and the clock runs on. Warp objects call it when a player
    // walks into them (not when one arrives standing in one). False when the map cannot load
    // (logged; with a transition, the failure shows only in the log).
    bool travel(std::string_view map, std::string_view spawn, std::optional<Transition> transition);
    bool travel(std::string_view map, std::string_view spawn); // the default fade
    // One optional destination. Preparing replaces the previous request and never moves the
    // party. Only a Ready request can be queued, for the start of the next fixed step.
    enum class TravelState { Idle, Loading, Ready, Queued, Failed };
    bool prepareTravel(std::string_view map, std::string_view spawn);
    TravelState travelState() const { return prepared_.state; }
    bool queuePreparedTravel();
    void cancelPreparedTravel();

    // How long the last travel's load and placement took, in milliseconds (§19 budget: 500).
    double lastTravelMs() const { return lastTravelMs_; }
    // The loaded map's metadata (§15.10).
    const scene::MapInfo& mapInfo() const { return mapInstance_.info; }
    // Fast-travel locations (§15.10): Spawn objects with a `location` property, discovered
    // when a player comes within kDiscoverRadius of them and kept as world-state values
    // ("discovered.<map>#<spawn>" = the location's name), in key order.
    static constexpr float kDiscoverRadius = 48.0f;
    struct Location {
        std::string map;
        std::string spawn;
        std::string name; // a string key
    };
    std::vector<Location> discoveredLocations() const;
    bool fastTravel(const Location& location) { return travel(location.map, location.spawn); }
    // The player entities that travel() moves (PlayerControl or rpg::PlayerController).
    std::vector<entt::entity> players() const;
    // The optional minimap (§15.10, M13.7; app/minimap.hpp): drawn top-right over the world
    // while no screen is open, centred on the first player, with the players, party members,
    // enemies within desc.enemyRange (bosses brighter) and warps marked. Off by default.
    void setMinimap(MinimapDesc desc) { minimap_ = desc; }
    const MinimapDesc& minimap() const { return minimap_; }
    const MinimapReport& lastMinimap() const { return lastMinimap_; }

    // Rectangles drawn into the low-resolution target after the clear, in order, every frame.
    std::vector<DebugRect>& debugRects() { return debugRects_; }

    // The albedo atlas pages (§9.4): images added here can be drawn as debug sprites.
    render::Atlas& atlas() { return *atlas_; }
    const render::Atlas& atlas() const { return *atlas_; }
    // Atlas regions drawn after the debug rectangles, in order, every frame, before the scene's
    // sprites.
    std::vector<DebugSprite>& debugSprites() { return debugSprites_; }

    // The terrain (§10, roadmap M2.3): a map whose chunks are built into static instance
    // buffers and drawn before the debug sprites. tiles maps the style's TileIds to atlas
    // regions. Replaces any previous map. The scene gets a copy for collision (Scene::setMap).
    void setTerrain(world::TileMap map, world::TerrainStyle style,
                    std::vector<render::AtlasRegion> tiles);
    // The logical terrain map, for edits (null without one); after changing a cell, call
    // terrainCellChanged so the chunks that read it are rebuilt, and the scene's copy of the
    // cell and its collision walls follow.
    world::TileMap* terrainMap() { return logicalTerrain_ ? &*logicalTerrain_ : terrain_.map(); }
    void terrainCellChanged(glm::ivec2 cell);
    const render::Terrain& terrain() const { return terrain_; }

    // Loads a Tiled map (§13.1, roadmap M4.4) through the asset manager and makes it the
    // terrain: its tiles are packed into the atlas, Collision objects and per-tile shapes become
    // static walls, and the Entities layers' objects are spawned from prefabs (entities spawned
    // by a previous loadMap are destroyed). desc.assets defaults to the engine's asset manager.
    // False (logged) when the map cannot be read; the previous map stays.
    bool loadMap(std::string_view path, scene::MapSpawnDesc desc = {});
    // The loaded map as parsed (null before loadMap), and what its instantiation made.
    const world::TiledMap* tiledMap() const { return mapAsset_.valid() ? &*mapAsset_ : nullptr; }
    const scene::MapInstance& mapInstance() const { return mapInstance_; }

    // Hot reload (§13.3, roadmap M4.7): reloads changed assets (images, sprite sheets and maps,
    // which are applied again in place: tiles re-packed, entities respawned at their current
    // positions) and rebuilds the quad shaders when a file under shaders/ in the asset folders
    // changes (it overrides the built-in source of the same path). Development builds call it
    // from tick() every AssetDesc::pollSeconds; returns how many things changed.
    // Script files (M10.6) are polled too: an edited script runs again in place (ScriptHost).
    std::size_t pollHotReload();
    // Rebuilds the quad shaders from shaders/ overrides and the built-in sources; on an error
    // the current programs stay (logged).
    bool reloadShaders();

    // The camera that the next frame renders with.
    Camera& camera() { return camera_; }
    // How the last rendered frame snapped the camera: framebuffer origin, size and margin, the
    // smooth fraction and the dither origin.
    const render::CameraView& cameraView() const { return cameraView_; }

    // Sprite, quad and draw-call numbers of the last rendered game frame.
    const RenderStats& renderStats() const { return renderStats_; }

    // CPU picking (§9.12, §17, M10.1): the entity whose sprite the last rendered frame shows at
    // framebuffer pixel `pixel` (cursorTargetPixel), tested against the atlas's alpha masks and
    // the nearness planes as the depth test resolves them, terrain in front included. nullopt
    // for empty ground or sky.
    // An explicit floor isolates sprites and terrain before resolving depth.
    std::optional<entt::entity> pickEntity(glm::ivec2 pixel, int floor = -1) const;
    std::optional<rpg::NavCell> pickDestination(glm::ivec2 pixel, int floor,
                                                const rpg::NavGrid& grid) const;
    // The last frame's sprite quads with their entities (render/pick.hpp).
    std::span<const render::PickEntry> pickEntries() const { return picks_; }
    // The editor's selection (the Viewport panel's click); entt::null when none.
    entt::entity selected() const { return selected_; }
    void select(entt::entity e) { selected_ = e; }

    void setQuality(render::Quality quality) { options_.quality = quality; }
    render::Quality quality() const { return options_.quality; }
    // Blocking capture. Pipeline slots in order, then UI and output. Unissued slots are negative.
    std::vector<double> finishPassTimings() { return passTimers_.finishFrame(); }

    // The frame's passes (§9.5, roadmap M5.1): "gbuffer" (opaque quads and terrain into A, N, E
    // and Depth), "lighting" (L), "composite" (C = A · L + E) and "resolve" (C encoded into the
    // low-resolution target, "Target"), then the upscale. Games insert, replace or disable passes
    // by name; GBuffer gives the targets.
    render::Pipeline& pipeline() { return pipeline_; }
    // The render debug panel (§9.12, §17 Render; roadmap M5.8): which buffer the frame shows,
    // passes switched on and off (refused, with the reason in *why, when the list would read a
    // target no pass writes), and each pass's GPU time in ms (negative until measured; the
    // times lag the frame by one or two).
    void setDebugView(render::DebugView view) { debugView_ = view; }
    render::DebugView debugView() const { return debugView_; }
    bool setPassEnabled(std::string_view name, bool enabled, std::string* why = nullptr);
    double passMilliseconds(std::string_view name) const;
    render::GBuffer& gbuffer() { return *gbuffer_; }
    // Palette mode (§9.11, roadmap M7.1): every pixel of the low-resolution target becomes the
    // palette colour nearest to it in OKLab, after a world-anchored Bayer offset of up to
    // ±dither/2 sRGB codes (0: no dithering), so lighting gradients turn into dithered pixel
    // ramps. Building the LUT takes 64 draws; the debug views bypass it. loadPalette reads a
    // .hex or .gpl file through the asset folders.
    bool setPalette(const assets::Palette& palette, float dither = kDefaultPaletteDither);
    bool loadPalette(std::string_view path, float dither = kDefaultPaletteDither,
                     std::string* error = nullptr);
    void clearPalette() { paletteOn_ = false; }
    const assets::Palette* palette() const {
        return paletteOn_ ? &paletteLut_->palette() : nullptr;
    }
    void setPaletteDither(float dither) { paletteDither_ = dither; }
    float paletteDither() const { return paletteDither_; }
    static constexpr float kDefaultPaletteDither = 24.0f;
    // Environment presets (roadmap M7.3): reads a JSON preset through the asset folders over
    // the scene's current environment (a preset names only what it changes) and applies its day
    // cycle. The Environment panel's "Save preset" leaves its JSON in savedEnvironment().
    bool loadEnvironment(std::string_view path, std::string* error = nullptr);
    const std::string& savedEnvironment() const { return savedEnvironment_; }
    // The preset loadEnvironment read last (empty before); saveEnvironment writes the scene's
    // environment there, or to `path`, as JSON in the asset folders (§17, M10.2). The
    // Environment panel's "Save preset" calls it.
    const std::string& environmentPath() const { return environmentPath_; }
    bool saveEnvironment(std::string_view path = {}, std::string* error = nullptr);

    // Editing entities (§17, roadmap M10.2). spawnPrefab instantiates a prefab file (a virtual
    // path) at pos, named after the file; savePrefab writes the entity's components as prefab
    // JSON (sim/scene/inspect.hpp). Both report failures in *error.
    entt::entity spawnPrefab(std::string_view path, glm::vec3 pos, std::string* error = nullptr);
    bool savePrefab(entt::entity e, std::string_view path, std::string* error = nullptr);
    // Writes text to a virtual path: over the file a mount already has there, otherwise into the
    // last mounted folder (directories created).
    bool writeAssetText(std::string_view path, std::string_view text, std::string* error = nullptr);
    // Grading LUTs (§9.11, roadmap M7.2) by name: Environment::gradeLut and gradeLutB name them.
    // A name not added here is loaded as a PNG strip through the asset folders the first time
    // it is used; one that fails is logged once and grades as identity.
    bool addGradingLut(std::string_view name, const assets::Image& strip,
                       std::string* error = nullptr);
    // The LUT for a name (null for an empty name or one that failed to load).
    const gfx::Texture3D* gradingLut(std::string_view name);
    // The built-in identity LUT's name.
    static constexpr std::string_view kIdentityLut = "builtin:identity";
    render::Heightfield& heightfield() { return *heightfield_; }
    // The resolve pass: grading, vignette and palette from the environment and settings.
    void resolve();
    // Builds the default pass list (Engine::create calls it).
    void buildPipeline();
    // Collects the visible lights (Light components and emitter slices) into frameLights_ and
    // the visible light sprites into frameLightSprites_.
    void gatherLights();
    // Collects the visible blob shadows into frameBlobs_, and the silhouettes into
    // frameSilhouettes_ while the sun is up.
    void gatherShadows();
    // Stamps the occluders and re-centres the shadow heightfield on the frame.
    void updateHeightfield();
    // The frame's origin and depth range, for passes that rebuild world positions.
    render::LightView frameLightView() const;
    // Seconds of simulation, for the wind's drift of fog and clouds (M7.4).
    double atmosphereSeconds() const;
    // The light of the translucent and reflection passes: the scene's, with pass 3's lights.
    render::TranslucentLight frameTranslucentLight() const;
    // Backdrop layers and light shafts for this frame (§9.10, M7.5).
    void gatherBackdrops();
    void gatherShafts();
    // The wind and the actors that bend ground cover, for this frame (M8.3).
    void gatherWind();
    // The palette tables texture (uploaded when the scene's tables change) and each cycle's
    // step at this frame's time (M8.6).
    void gatherPalette();
    // The reveal focus (fx::RevealFocus, M8.7) on screen this frame, if there is one.
    void gatherReveal();

    // With EngineOptions::captureFrames, the last rendered frame read back before present, as
    // RGBA8 with rows top to bottom; empty otherwise.
    // lastTarget(): the low-resolution target before the upscale pass. Goldens compare this, so
    // they do not depend on the window size or scale mode (roadmap M1.2). With the smooth camera
    // it is the whole (W+2)×(H+2) framebuffer, margin included.
    const assets::Image& lastTarget() const { return lastTarget_; }
    // The target's depth buffer, read back with lastTarget(): row · width + col, in [0, 1].
    const std::vector<float>& lastTargetDepth() const { return lastTargetDepth_; }
    // The depth range of the last rendered frame (§4.3); with cameraView().origin it turns a
    // depth back into a world position (reconstructWorld, §4.4).
    const DepthRange& depthRange() const { return depthRange_; }
    // lastFrame(): the window as presented, after the upscale and the overlay, alpha forced to
    // 255 (the default framebuffer's alpha is not guaranteed to be kept).
    const assets::Image& lastFrame() const { return lastFrame_; }
    // lastUi(): the UI target as drawn, premultiplied alpha (UI goldens compare this).
    const assets::Image& lastUi() const { return lastUi_; }

    // The framebuffer pixel under the mouse (§9.12 picking), from the last frame's layout, or
    // nothing when the mouse is outside the window or the view. Add cameraView().origin for the
    // projected art texel. Divide by worldLayout().artPixelsPerUnit for logical units.
    std::optional<glm::ivec2> cursorTargetPixel() const;

    // A line of game text for the F1 overlay's "Game" section (demos show what is under the
    // cursor there); empty hides the section.
    void setOverlayNote(std::string note) { overlayNote_ = std::move(note); }
    const std::string& overlayNote() const { return overlayNote_; }

    // The window's size in device pixels (SDL_GetWindowSizeInPixels, so high-DPI is native).
    glm::ivec2 framebufferSize() const { return window_->pixelSize(); }

    // The scale mode (§9.12). A change takes effect from the next rendered frame.
    ScaleMode scaleMode() const { return scaleMode_; }
    void setScaleMode(ScaleMode mode) { scaleMode_ = mode; }
    // The layout of the last rendered frame: target size, scale and where the target sits in
    // the window. Before the first frame, the layout for the current window size.
    const render::OutputLayout& outputLayout() const { return layout_; }

    // Interface coordinates start at the full UI target's top left. Anchor
    // controls inside uiSafeArea(), and use windowToUi for device-pixel picks.
    const render::OutputLayout& uiLayout() const { return uiLayout_; }
    const ui::Rect& uiSafeArea() const { return uiSafe_; }
    std::optional<glm::ivec2> windowToUi(glm::vec2 pixel) const;

    // The world pass may use a different pixel grid from the UI.
    const render::OutputLayout& worldLayout() const { return worldLayout_; }
    Loop& loop() { return loop_; }
    const Loop& loop() const { return loop_; }
    std::uint64_t frameCount() const { return frames_; }

private:
    Engine(const AppDesc& desc, const EngineOptions& options,
           std::unique_ptr<platform::Window> window);

    // Draws the overlay into the current frame when it is visible (dev builds).
    void renderOverlay(double alpha);

public:
    // What the editor's panels asked for in one frame (M10.2). The panels fill it; tests can
    // call applyEditorRequests directly, as the panels' buttons would.
    struct EditorRequests {
        std::uint32_t select = 0xffffffffu;
        std::uint32_t destroy = 0xffffffffu;
        bool spawn = false; // spawnPath at the view's centre
        bool savePrefab = false; // the selection to savePrefabPath
        bool saveEnvironment = false;
        struct Edit {
            std::string component;
            std::string field;
            scene::FieldValue value;
        };
        std::vector<Edit> edits{}; // on the selection
    };
    void applyEditorRequests(EditorRequests requests);
    std::string& editorSpawnPath() { return spawnPath_; }
    // The Lights panel's mute and solo (M10.3): mute toggles a light's enabled flag; solo turns
    // every other light off until the same light is soloed again (or another is).
    void muteLight(entt::entity light);
    void soloLight(entt::entity light);
    entt::entity soloedLight() const { return soloLight_; }
    // Opens or closes the Profiler, Render, Physics, Lights, Assets, Environment and Database
    // panels.
    void setEnginePanels(bool profiler, bool render, bool physics, bool lights, bool assets,
                         bool environment = false, bool database = false) {
        databasePanel_ = database;
        environmentPanel_ = environment;
        profilerPanel_ = profiler;
        renderPanel_ = render;
        physicsPanel_ = physics;
        lightsPanel_ = lights;
        assetsPanel_ = assets;
    }
    std::string& editorPrefabPath() { return savePrefabPath_; }
    const std::string& editorMessage() const { return editorMessage_; }

private:
    // Fills physicsDraw_ from the scene for the last rendered view.
    void buildPhysicsDebugDraw();

    void fixedUpdate(double dt);
    // Packs an image asset into the atlas (in place when it still fits, for reloads) and records
    // its region at spriteImages_[id].
    void uploadSpriteImage(assets::AssetId id, const assets::Image& image,
                           const std::optional<assets::Image>& material = std::nullopt,
                           const std::optional<assets::Image>& emissive = std::nullopt);
    // Builds the render list from the debug sprites and draws it into the bound target.
    void drawSprites(const render::QuadView& view, float alpha);
    bool renderAndPresent(double alpha, int steps);

    AppDesc desc_;
    EngineOptions options_;
    std::unique_ptr<platform::Window> window_;
    std::unique_ptr<render::Output> output_; // GL objects: destroyed before the window
    std::unique_ptr<render::UiRenderer> uiRenderer_;
    ui::DrawList ui_;
    ui::DrawList uiOverlay_; // the screen stack, rebuilt every frame
    CutsceneDirector cutscene_{*this};
    ui::UiStack uiStack_;
    std::optional<ui::Theme> uiTheme_;
    bool uiThemeTried_ = false;
    ui::UiActions uiActions_;
    ui::NavRepeat navRepeat_;
    scene::Tweens uiTweens_;
    struct TransitionState {
        bool active = false;
        Transition spec{};
        std::function<void(Engine&)> midpoint;
        bool midpointDone = false;
        bool midpointPending = false;
        float elapsed = 0.0f;
        float amount = 0.0f;
    } transition_;
    void stepTransition(float dt);
    std::map<std::string, ui::FontFace, std::less<>> uiFonts_;
    std::map<std::string, assets::AnyHandle, std::less<>> layerAssets_; // SpriteLayer paths
    std::map<std::string, ui::TextureId, std::less<>> uiImages_;
    std::map<std::string, audio::Bytes, std::less<>> uiSounds_;
    std::unique_ptr<render::GBuffer> gbuffer_;
    std::unique_ptr<render::Heightfield> heightfield_;
    std::unique_ptr<render::PaletteLut> paletteLut_;
    std::map<std::string, gfx::Texture3D, std::less<>> gradingLuts_; // empty texture: failed
    bool paletteOn_ = false;
    std::string savedEnvironment_;
    std::string environmentPath_;
    std::unique_ptr<script::ScriptHost> scripts_; // with OBSKUR_SCRIPTING
    rpg::WorldState world_;
    data::Strings strings_;
    data::Records records_;
    std::unique_ptr<data::RecordDb> recordDb_;
    bool databasePanel_ = false;
    std::string uiFontLocale_; // the locale whose font the theme has now
    std::vector<std::filesystem::path> stringsMounts_; // the mounts the tables were read from
    bool stringsRead_ = false;
    void applyLocale();
    // Reads the string tables again when folders were mounted since they were read.
    void syncStrings();
    std::string scriptLine_;
    entt::entity scriptSpeaker_ = entt::null;
    void drawScriptLine();
    void syncSpriteLayers();
    void drawInteractPrompt();
    void drawDamageNumbers();
    void drawBarks();
    std::unique_ptr<DialogueDirector> dialogue_;
    std::unique_ptr<rpg::QuestTracker> quests_;
    std::string trackedQuestLine();
    void drawGameHud();
    bool pollHud();
    struct LiveHud;
    std::shared_ptr<LiveHud> liveHud_;
    std::map<std::string, std::optional<ui::Icon>, std::less<>> uiImageIcons_;
    ProjectSystems projectSystems_;
    std::shared_ptr<const rpg::SkillTree> skills_;
    std::shared_ptr<const rpg::Reputation> reputation_;
    std::shared_ptr<const rpg::Crafting> crafting_;
    bool standingsChanged_ = false;
    std::shared_ptr<rpg::ProjectCombat> projectCombat_;
    HudDesc hud_;
    HudReport lastHud_;
    void attachScripts();
    void detachScripts();
    bool entitiesPanel_ = false; // the Entities and Inspector panels (M10.2)
    bool inspectorPanel_ = false;
    std::string entityFilter_;
    // The consolidated engine panels (M10.3).
    bool profilerPanel_ = false;
    bool renderPanel_ = false;
    bool physicsPanel_ = false;
    bool lightsPanel_ = false;
    bool assetsPanel_ = false;
    bool lightGizmos_ = true;
    std::string assetFilter_;
    entt::entity soloLight_ = entt::null;
    std::vector<std::pair<entt::entity, bool>> soloSaved_; // the lights' enabled flags before solo
    std::string spawnPath_;
    std::string savePrefabPath_;
    std::string editorMessage_;
    bool environmentPanel_ = false;
    bool viewportPanel_ = false; // the editor's Viewport and Console panels (M10.1)
    bool consolePanel_ = false;
    float paletteDither_ = kDefaultPaletteDither;
    render::Pipeline pipeline_;
    // What the current frame's passes draw: the framebuffer size and origin, the tile clock and
    // the interpolation alpha.
    glm::ivec2 frameTarget_{0, 0};
    glm::ivec2 frameOrigin_{0, 0};
    int frameTimeMs_ = 0;
    std::vector<render::PointLight> frameLights_; // the lights of the current frame
    std::vector<render::LightSpriteQuad> frameLightSprites_; // and its light sprites
    std::vector<render::BackdropQuad> frameBackdrops_; // its backdrop layers (M7.5)
    std::vector<render::LightShaftQuad> frameShafts_; // and its light shafts (M7.5)
    std::vector<render::BlobShadowQuad> frameBlobs_; // and its blob shadows
    std::vector<render::SilhouetteQuad> frameSilhouettes_; // and its silhouettes
    std::vector<render::OccluderStamp> frameOccluders_; // and its occluders
    bool warnedLights_ = false;
    render::DebugView debugView_ = render::DebugView::Final;
    gfx::GpuTimers passTimers_;
    std::string passProblem_; // the last pass toggle the panel could not make
    bool warnedEmitters_ = false;
    bool warnedLightSprites_ = false;
    float frameAlpha_ = 0.0f;
    std::unique_ptr<render::Atlas> atlas_;
    std::unique_ptr<render::QuadBatcher> batcher_;
    // After the GL objects it uploads into, before everything that may hold handles, so
    // handles go first; ~Engine drops its callbacks before any member is destroyed.
    std::unique_ptr<assets::AssetManager> assets_;
#if OBSKUR_EDITOR
    std::unique_ptr<editor::DebugOverlay> overlay_; // declared after window_: destroyed first
    std::vector<editor::OverlayLine> overlayLines_; // the physics debug draw, in window pixels
    std::vector<editor::OverlayLabel> overlayLabels_;
#endif
    SteadyClock clock_;
    Loop loop_;
    std::uint64_t frames_ = 0;
    std::uint64_t lastRenderNs_ = 0;
    FrameStats frameStats_;
    std::function<void(double)> fixedUpdateHook_;
    std::vector<DebugRect> debugRects_;
    std::vector<DebugSprite> debugSprites_;
    std::unique_ptr<scene::Scene> scene_;
    std::unique_ptr<audio::AudioEngine> audio_;
    std::unique_ptr<audio::AudioSystem> audioSystem_; // after audio_: destroyed first
    std::unique_ptr<audio::Soundscape> soundscape_;
    std::uint64_t lastAudioNs_ = 0;
    input::Devices devices_;
    platform::GamepadRumble rumble_;
    void attachCombatFeedback();
    void onImpact(const rpg::Damaged& hit);
    void onIntent(entt::registry&, entt::entity actor);
    void playCombatFeedback();
    std::vector<entt::entity> newIntents_;
    bool impact_ = false;
    bool critical_ = false;
    bool focusHit_ = false;
    bool heavyHit_ = false;
    std::optional<input::InputRecording> recording_;
    std::optional<input::InputRecording> replay_;
    std::size_t replayNext_ = 0;
    std::vector<render::AtlasRegion> spriteImages_;
    render::AtlasRegion particlePixel_{}; // a white texel for pixel particles (M8.1)
    render::QuadWind frameWind_{}; // the wind for ground cover this frame (M8.3)
    render::QuadPalette framePalette_{}; // palette cycle steps this frame (M8.6)
    render::QuadReveal frameReveal_{}; // the reveal focus this frame (M8.7)
    bool frameRevealOn_ = false;
    gfx::Texture paletteTexture_;
    std::uint64_t paletteRevision_ = 0;
    FrameArena frameArena_; // extraction scratch, reset every frame (§9.2)
    render::RenderList renderList_; // rebuilt every frame; keeps its storage
    std::vector<render::PickEntry> picks_; // the sprite quads' entities, for picking (M10.1)
    entt::entity selected_ = entt::null;
    render::Terrain terrain_;
    // Only for dense art, where terrain_ uses texel units.
    std::optional<world::TileMap> logicalTerrain_;
    // The map loaded by loadMap and the handles its entities need (released before assets_).
    assets::Handle<world::TiledMap> mapAsset_;
    std::vector<assets::Handle<assets::Image>> generatedImages_; // addSpriteImage
    scene::MapInstance mapInstance_;
    Settings settings_;
    input::Bindings bindings_ = input::defaultBindings();
#if OBSKUR_EDITOR
    Playtest playtest_;
#endif
    std::unique_ptr<GameFlow> flow_;
    bool autosave_ = false;
    std::string saveProfile_;
    std::string quicksave_;
    std::string prefPath_;
    scene::MapSpawnDesc mapDesc_;
    std::vector<render::AtlasRegion> mapRegions_; // by TileId, reused on reload
    std::map<std::string, std::int64_t> shaderStamps_;
    std::uint64_t lastPollNs_ = 0;
    void applyMap(bool reload);
    // Map travel (engine_travel.cpp).
    struct PreparedTravel {
        TravelState state = TravelState::Idle;
        std::string spawn;
        assets::Handle<world::TiledMap> map;
        std::map<std::string, assets::Handle<scene::Prefab>> prefabs;
        std::vector<assets::AnyHandle> fields;
        bool scannedMap = false;
        bool scannedPrefabs = false;
    } prepared_;
    void updatePreparedTravel();
    void activatePreparedTravel();
    void failPreparedTravel(std::string_view reason);
    void checkPreparedReload(assets::AssetId id);
    double lastTravelMs_ = 0.0;
    std::vector<bool> warpOccupied_; // by mapInstance_.warps index: a player stood in it
    std::string mapMusic_, mapAmbience_; // what the current map's info set, to clear after
    bool mapIndoor_ = false;
    struct Weather {
        float rain = 0.0f, snow = 0.0f, leaves = 0.0f, cloudCover = 0.0f;
    } outdoorWeather_; // kept while indoors
    MinimapDesc minimap_;
    MinimapReport lastMinimap_;
    ui::TextureId minimapTexture_ = ui::kWhiteTexture;
    glm::ivec2 minimapSize_{0, 0};
    bool minimapDirty_ = true;
    void drawMinimapOverlay();
    bool placeParty(std::string_view spawn);
    void applyMapInfo();
    void refreshWarps();
    void stepTravel();
    RenderStats renderStats_;
    Camera camera_;
    render::CameraView cameraView_;
    bool drawPhysics_ = false;
    std::vector<physics::PhysicsWorld::DebugShape> physicsShapes_; // debug draw scratch
    render::PhysicsDebugDraw physicsDraw_;
    ScaleMode scaleMode_ = ScaleMode::IntegerExpand;
    render::OutputLayout layout_;
    render::OutputLayout worldLayout_;
    render::OutputLayout uiLayout_;
    ui::Rect uiSafe_;
    void updateLayouts(glm::ivec2 window);
    DepthRange depthRange_;
    assets::Image lastTarget_;
    std::string overlayNote_;
    std::vector<float> lastTargetDepth_;
    assets::Image lastFrame_;
    assets::Image lastUi_;
};

} // namespace obskur
