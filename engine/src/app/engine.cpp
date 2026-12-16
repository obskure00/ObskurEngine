#include "app/engine.hpp"

#include "core/hash.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/handle.hpp"
#include "gfx/state.hpp"
#include "gfx/timer.hpp"
#include "platform/input_events.hpp"
#include "render/atlas.hpp"
#include "render/extract.hpp"
#include "render/gbuffer.hpp"
#include "render/heightfield.hpp"
#include "render/output.hpp"
#include "render/quad_batcher.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/items.hpp"
#include "rpg/records.hpp"
#include "sim/anim/animator.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/fx/wind.hpp"
#include "sim/particles/particles.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/inspect.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_walls.hpp"

#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <glm/trigonometric.hpp>

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace obskur {
namespace {

std::uint8_t toUnorm8(float v) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

bool verifyClear(const platform::Window& window, const glm::vec4& c) {
    const glm::ivec2 size = window.pixelSize();
    const glm::u8vec4 got = gfx::readPixel(size.x / 2, size.y / 2);
    const glm::u8vec4 want{toUnorm8(c.r), toUnorm8(c.g), toUnorm8(c.b), toUnorm8(c.a)};
    for (int i = 0; i < 3; ++i) { // alpha of the default framebuffer is not guaranteed to be kept
        if (std::abs(int(got[i]) - int(want[i])) > 1) {
            log::error("clear check failed: got {} {} {} {}, want {} {} {} {}", got.r, got.g, got.b,
                       got.a, want.r, want.g, want.b, want.a);
            return false;
        }
    }
    log::info("clear check passed: {} {} {}", got.r, got.g, got.b);
    return true;
}

} // namespace

std::unique_ptr<Engine> Engine::create(const AppDesc& desc, const EngineOptions& options) {
    // RPG components in prefabs and scripts: PlayerController, Interactable and the stock props
    // (M12.3), Chest and Pickup (M12.4), Faction, Hurtbox and Attacker (M12.6), NavMover and
    // Follower (M13.2), Perception, Footsteps and Brain (M13.3), Enemy
    // and Spawner (M13.4).
    rpg::registerActorTypes();
    rpg::registerItemTypes();
    rpg::registerCombatTypes();
    rpg::registerDamageTypes();
    rpg::registerAbilityTypes();
    rpg::registerSteeringTypes();
    rpg::registerPerceptionTypes();
    rpg::registerBrainTypes();
    rpg::registerEnemyTypes();
    auto window = platform::Window::create({
        .title = desc.title,
        .width = desc.window.width,
        .height = desc.window.height,
        .hidden = options.hidden,
        .vsync = true,
        .debugContext = gfx::kGlDebugBuild,
    });
    if (!window || !gfx::init(platform::Window::glLoader())) return nullptr;
    auto engine = std::unique_ptr<Engine>(new Engine(desc, options, std::move(window)));
    // The RPG record types (M12): a project's data/ folders load as typed records.
    rpg::registerRecords(engine->records_);
    std::string error;
    engine->output_ = render::Output::create(&error);
    if (!engine->output_) {
        log::error("could not build the upscale pass: {}", error);
        return nullptr;
    }
    engine->output_->ensureTarget(engine->layout_.targetSize);
    engine->uiRenderer_ = render::UiRenderer::create(&error);
    if (!engine->uiRenderer_) {
        log::error("could not build the UI renderer: {}", error);
        return nullptr;
    }
    engine->gbuffer_ = render::GBuffer::create(&error);
    if (!engine->gbuffer_) {
        log::error("could not build the composite passes: {}", error);
        return nullptr;
    }
    engine->heightfield_ = render::Heightfield::create(&error);
    if (!engine->heightfield_) {
        log::error("could not build the shadow heightfield: {}", error);
        return nullptr;
    }
    engine->paletteLut_ = render::PaletteLut::create(&error);
    if (!engine->paletteLut_) {
        log::error("could not build the palette LUT program: {}", error);
        return nullptr;
    }
    engine->buildPipeline();
    engine->batcher_ = render::QuadBatcher::create(&error);
    if (!engine->batcher_) {
        log::error("could not build the quad batcher: {}", error);
        return nullptr;
    }
    engine->atlas_ = std::make_unique<render::Atlas>(
        render::AtlasDesc{.pageSize = desc.render.atlasPageSize, .label = "atlas albedo"});
    // Hidden windows (CI, render tests) open no audio device either: they mix nothing.
    engine->audio_ = audio::AudioEngine::create({.device = options.audio && !options.hidden});
    if (engine->audio_) {
        engine->audioSystem_ = std::make_unique<audio::AudioSystem>(*engine->audio_);
        engine->soundscape_ = std::make_unique<audio::Soundscape>(*engine->audio_);
    }
    engine->assets_ = std::make_unique<assets::AssetManager>(
        assets::AssetManagerDesc{.workers = desc.assets.workers});
    for (const std::string& folder : desc.assets.folders) {
        engine->assets_->vfs().mount(std::filesystem::path(folder));
    }
    Engine* const self = engine.get();
    engine->assets_->onReady<assets::Image>([self](assets::AssetId id, const assets::Image& image) {
        self->uploadSpriteImage(id, image);
    });
    engine->assets_->onReady<anim::SpriteSheet>(
        [self](assets::AssetId id, const anim::SpriteSheet& sheet) {
            self->uploadSpriteImage(id, sheet.albedo, sheet.material(), sheet.emissiveMap());
        });
    // The atlas keeps the texels until a later milestone reclaims space; the slot no longer
    // draws.
    const auto emptySlot = [self](assets::AssetId id) {
        if (id < self->spriteImages_.size()) self->spriteImages_[id] = {};
    };
    // A reloaded map is applied again in place (hot reload, §13.1).
    engine->assets_->onReady<world::TiledMap>([self](assets::AssetId id, const world::TiledMap&) {
        if (self->mapAsset_.valid() && id == self->mapAsset_.id() && self->mapAsset_.ready()) {
            self->applyMap(true);
        }
    });
    engine->assets_->onRelease<assets::Image>(emptySlot);
    engine->assets_->onRelease<anim::SpriteSheet>(emptySlot);
    engine->scene_->setAssets(engine->assets_.get());
#if OBSKUR_EDITOR
    engine->overlay_ = editor::DebugOverlay::create(*engine->window_);
    if (!engine->overlay_) return nullptr;
    engine->overlay_->setVisible(options.showOverlay);
#endif
    // Settings and bindings from the preference path (M9.7). Hidden windows (CI, tests) keep
    // them in memory unless a path is given.
    engine->prefPath_ = options.prefPath;
    if (!engine->prefPath_.empty() && engine->prefPath_.back() != '/' &&
        engine->prefPath_.back() != '\\') {
        engine->prefPath_ += '/';
    }
    if (engine->prefPath_.empty() && !options.hidden) {
        engine->prefPath_ = platform::prefPath("ObskurEngine", desc.title);
    }
    if (!engine->prefPath_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(engine->prefPath_, ec);
    }
    engine->settings_.scaleMode = engine->scaleMode_;
    // String tables before the settings, which name the locale (M11.4).
    engine->syncStrings();
    data::setActiveStrings(&engine->strings_);
    engine->loadSettings();
    engine->applyLocale();
#if OBSKUR_SCRIPTING
    engine->scripts_ = std::make_unique<script::ScriptHost>(engine->assets_->vfs());
    engine->scripts_->setServices(
        {.assets = engine->assets_.get(),
         .playSound =
             [self](std::string_view path) { self->playSound(path, scene::AudioBus::Sfx); },
         .changeScene =
             [self](std::string_view map, std::string_view spawn) {
                 self->transition({},
                                  [map = std::string(map), spawn = std::string(spawn)](Engine& e) {
                                      if (!e.loadMap(map) || spawn.empty()) return;
                                      auto& reg = e.scene().registry();
                                      std::vector<entt::entity> players;
                                      for (const auto ent : reg.view<scene::PlayerControl>())
                                          players.push_back(ent);
                                      for (const auto ent : reg.view<rpg::PlayerController>())
                                          players.push_back(ent);
                                      for (const entt::entity p : players) e.placeAtSpawn(p, spawn);
                                  });
             },
         .world = &engine->world_,
         .say = [self](entt::entity speaker,
                       std::string_view text) { self->setScriptLine(speaker, text); },
         .setLocale = [self](std::string_view locale) { return self->setLocale(locale); },
         .spawnPoint = [self](std::string_view name) { return self->spawnPoint(name); }});
    engine->attachScripts();
#endif
    return engine;
}

Engine::Engine(const AppDesc& desc, const EngineOptions& options,
               std::unique_ptr<platform::Window> window)
    : desc_(desc),
      options_(options),
      window_(std::move(window)),
      loop_(clock_),
      lastRenderNs_(clock_.nowNs()),
      scaleMode_(options.scaleMode.value_or(desc.render.scaleMode)),
      layout_(
          render::computeOutputLayout(desc.render.resolution, window_->pixelSize(), scaleMode_)) {
    camera_.mode = options.cameraMode.value_or(desc.render.cameraMode);
    scene_ = std::make_unique<scene::Scene>();
}

Engine::~Engine() {
    if (data::activeStrings() == &strings_) data::setActiveStrings(nullptr);
    // The hook and the start callback go first: what they captured (a game's systems) may
    // still use the scene.
    fixedUpdateHook_ = nullptr;
    desc_.start = nullptr;
    // Then scripts end (their on_destroy may still read the scene).
    detachScripts();
    scripts_.reset();
    // Handles held by members (the scene, hooks) are released as those members go; the
    // callbacks would touch members already destroyed.
    if (assets_) assets_->clearCallbacks();
    layerAssets_.clear(); // declared before assets_: release them while it lives
}

void Engine::attachScripts() {
#if OBSKUR_SCRIPTING
    if (scripts_ && scene_) scripts_->attach(*scene_);
#endif
}

void Engine::detachScripts() {
#if OBSKUR_SCRIPTING
    if (scripts_) scripts_->detach();
#endif
}

std::uint32_t Engine::addSpriteImage(std::string_view name, assets::Image image,
                                     const assets::Image* emissive) {
    auto handle = assets_->add<assets::Image>(name, std::move(image));
    const assets::AssetId id = handle.id();
    if (id >= spriteImages_.size() || spriteImages_[id].size.x <= 0) return ~std::uint32_t{0};
    if (emissive != nullptr && !atlas_->setEmissive(spriteImages_[id], *emissive)) {
        log::warn("{}: the emissive map does not match the image", name);
    }
    generatedImages_.push_back(std::move(handle));
    return id;
}

void Engine::uploadSpriteImage(assets::AssetId id, const assets::Image& image,
                               const std::optional<assets::Image>& material,
                               const std::optional<assets::Image>& emissive) {
    if (spriteImages_.size() <= id) spriteImages_.resize(static_cast<std::size_t>(id) + 1);
    render::AtlasRegion& slot = spriteImages_[id];
    std::optional<render::AtlasRegion> placed;
    if (slot.size.x > 0) placed = atlas_->replace(slot, image);
    if (!placed) placed = atlas_->add(image);
    if (placed) {
        slot = *placed;
        // A reload without material layers puts the neutral material back.
        if (material) {
            atlas_->setMaterial(slot, *material);
        } else if (atlas_->materialTexture().layers() > 0) {
            atlas_->setMaterial(slot,
                                assets::Image(image.width, image.height, render::kNeutralMaterial));
        }
        if (emissive) {
            atlas_->setEmissive(slot, *emissive);
        } else if (atlas_->emissiveTexture().layers() > 0) {
            atlas_->setEmissive(slot, assets::Image(image.width, image.height, {0, 0, 0, 0}));
        }
    } else {
        log::error("assets: {} ({}x{}) does not fit the atlas", assets_->path(id), image.width,
                   image.height);
        slot = {};
    }
}

bool Engine::tick() {
#if OBSKUR_EDITOR
    // Hot reload in development builds (§13.3): poll the files a few times a second.
    if (desc_.assets.hotReload) {
        const std::uint64_t now = clock_.nowNs();
        if (now - lastPollNs_ >= static_cast<std::uint64_t>(desc_.assets.pollSeconds * 1e9)) {
            lastPollNs_ = now;
            pollHotReload();
        }
    }
#endif
    assets_->update();
    const TickResult r = loop_.tick([this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(r.alpha, r.steps);
}

bool Engine::step(int n) {
    assets_->update();
    loop_.step(n, [this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(1.0, n);
}

#if OBSKUR_EDITOR
bool Engine::handleEvent(const SDL_Event& event) {
    if (overlay_->handleEvent(event)) return true;
    platform::applyInputEvent(event, devices_);
    return false;
}

bool Engine::overlayVisible() const {
    return overlay_->visible();
}

void Engine::setOverlayVisible(bool visible) {
    overlay_->setVisible(visible);
}

std::uint64_t Engine::overlayFrameCount() const {
    return overlay_->renderedFrames();
}

bool Engine::editorPanelDrawn(std::string_view title) const {
    return overlay_->windowDrawn(title);
}

void Engine::buildPhysicsDebugDraw() {
    physicsShapes_.clear();
    physicsDraw_.clear();
    const glm::vec2 zRange = desc_.render.heightRange;
    glm::vec2 lo, hi;
    render::viewWorldBounds(cameraView_.origin, cameraView_.framebufferSize, zRange, lo, hi);
    scene_->physicsDebugShapes(lo, hi, physicsShapes_);
    render::buildPhysicsDebugDraw(physicsShapes_, zRange, physicsDraw_);
}

void Engine::renderOverlay(double alpha) {
    if (!overlay_->visible()) return;
    // The physics debug draw, projected into window pixels: world → projected pixel → the view's
    // pixel (less the smooth margin and fraction, §4.7) → the window (§9.12).
    std::vector<editor::OverlayLine>& lines = overlayLines_;
    std::vector<editor::OverlayLabel>& labels = overlayLabels_;
    lines.clear();
    labels.clear();
    if (drawPhysics_) {
        buildPhysicsDebugDraw();
        const glm::vec2 shift =
            glm::vec2(cameraView_.origin + cameraView_.margin) + cameraView_.fraction;
        const auto toWindow = [&](glm::vec3 w) {
            return glm::vec2(layout_.dest.pos) + (project(w) - shift) * layout_.scale;
        };
        const auto colour = [](render::DebugColour c) -> std::uint32_t {
            switch (c) {
            case render::DebugColour::Wall:
                return 0xffd0a060u; // blue-grey
            case render::DebugColour::Ledge:
                return 0xff2090ffu; // orange
            case render::DebugColour::Boundary:
                return 0xff4040e0u; // red
            case render::DebugColour::Body:
                return 0xff40e040u; // green
            case render::DebugColour::Trigger:
                return 0xffe0e040u; // cyan
            case render::DebugColour::TriggerActive:
                return 0xff40ffffu; // yellow
            }
            return 0xffffffffu;
        };
        for (const render::DebugLine& l : physicsDraw_.lines) {
            lines.push_back({toWindow(l.a), toWindow(l.b), colour(l.colour)});
        }
        for (const render::DebugLabel& l : physicsDraw_.labels) {
            labels.push_back({toWindow(l.at), l.text, colour(l.colour)});
        }
    } else {
        physicsDraw_.clear();
    }
    // Light gizmos (M10.3): each light's reach as a circle on its own height, while the Lights
    // panel is open.
    if (lightsPanel_ && lightGizmos_) {
        const glm::vec2 shift =
            glm::vec2(cameraView_.origin + cameraView_.margin) + cameraView_.fraction;
        const auto toWindow = [&](glm::vec3 w) {
            return glm::vec2(layout_.dest.pos) + (project(w) - shift) * layout_.scale;
        };
        for (const auto [e, light, t] :
             scene_->registry().view<const scene::Light, const scene::Transform>().each()) {
            const std::uint32_t colour = light.enabled ? 0xff60e0ffu : 0x8060e0ffu;
            constexpr int kSegments = 32;
            for (int i = 0; i < kSegments; ++i) {
                const auto at = [&](int k) {
                    const float a = 6.2831853f * float(k) / float(kSegments);
                    return toWindow(
                        {t.x + light.radius * std::cos(a), t.y + light.radius * std::sin(a), t.z});
                };
                lines.push_back({at(i), at(i + 1), colour});
            }
        }
    }
    const gfx::StateCounters state = gfx::state::counters();
    const auto live = [](gfx::ObjectKind kind) { return gfx::liveObjectCount(kind); };
    std::vector<editor::RenderPassRow> passRows;
    for (std::size_t i = 0; i < pipeline_.passes().size(); ++i) {
        const render::Pass& pass = *pipeline_.passes()[i];
        passRows.push_back(
            {.name = pass.name(), .enabled = pass.enabled(), .gpuMs = passTimers_.milliseconds(i)});
    }
    int debugViewIndex = static_cast<int>(debugView_);
    // The Viewport panel's selection (M10.1): the selected entity's quads and a line about it.
    std::vector<glm::ivec4> selection;
    std::string selectionText;
    if (selected_ != entt::null && !scene_->registry().valid(selected_)) selected_ = entt::null;
    if (selected_ != entt::null) {
        const auto id = static_cast<std::uint32_t>(entt::to_integral(selected_));
        for (const render::PickEntry& p : picks_) {
            if (p.entity == id) {
                selection.push_back(
                    {p.quad.rect[0], p.quad.rect[1], p.quad.rect[2], p.quad.rect[3]});
            }
        }
        selectionText = std::format("Entity {}", id);
        if (const auto* t = scene_->registry().try_get<scene::Transform>(selected_)) {
            selectionText += std::format(" at ({:.1f}, {:.1f}, {:.1f})", t->x, t->y, t->z);
        }
    }
    // The Entities and Inspector panels (M10.2).
    std::vector<editor::EntityRow> rows;
    std::size_t total = 0;
    if (entitiesPanel_) {
        for (const entt::entity e : scene_->registry().view<scene::Transform>()) {
            ++total;
            if (!scene::entityMatches(scene_->registry(), e, entityFilter_)) continue;
            rows.push_back({static_cast<std::uint32_t>(entt::to_integral(e)),
                            scene::entityLabel(scene_->registry(), e)});
        }
        std::sort(rows.begin(), rows.end(),
                  [](const auto& a, const auto& b) { return a.id < b.id; });
    }
    std::vector<scene::InspectedComponent> components;
    std::string inspectorTitle;
    if (inspectorPanel_ && selected_ != entt::null) {
        components = scene::inspect(scene_->registry(), selected_, assets_.get());
        inspectorTitle = scene::entityLabel(scene_->registry(), selected_);
    }
    const auto selectedId = selected_ == entt::null
                                ? editor::kNoEntity
                                : static_cast<std::uint32_t>(entt::to_integral(selected_));
    std::uint32_t selectRequest = editor::kNoEntity;
    std::uint32_t destroyRequest = editor::kNoEntity;
    bool spawnRequest = false;
    bool saveRequest = false;
    bool saveEnvironmentRequest = false;
    std::vector<editor::FieldEdit> edits;
    // Profiler (M10.3): the last step's phases and their systems.
    std::vector<editor::TimingRow> timings;
    if (profilerPanel_) {
        for (std::size_t i = 0; i < scene::kPhaseCount; ++i) {
            const auto phase = static_cast<scene::Phase>(i);
            const auto systems = scene_->systems().systemTimings(phase);
            if (systems.empty()) continue;
            timings.push_back({std::string(scene::phaseName(phase)),
                               scene_->systems().phaseMilliseconds(phase), true});
            for (const auto& s : systems) {
                timings.push_back({std::string(s.name), s.milliseconds, false});
            }
        }
    }
    // Lights (M10.3).
    std::vector<editor::LightRow> lightRows;
    if (lightsPanel_) {
        for (const auto [e, light] : scene_->registry().view<const scene::Light>().each()) {
            lightRows.push_back({static_cast<std::uint32_t>(entt::to_integral(e)),
                                 scene::entityLabel(scene_->registry(), e),
                                 light.kind == scene::LightKind::Spot ? "spot" : "point",
                                 light.radius, light.intensity, light.enabled});
        }
        std::sort(lightRows.begin(), lightRows.end(),
                  [](const auto& a, const auto& b) { return a.id < b.id; });
    }
    // Assets (M10.3): failed ones first, the missing-asset report.
    std::vector<editor::AssetRow> assetRows;
    if (assetsPanel_) {
        for (const assets::AssetId id : assets_->liveIds()) {
            const std::string& path = assets_->path(id);
            const std::string_view kind = assets_->kind(id);
            if (!assetFilter_.empty() && path.find(assetFilter_) == std::string::npos &&
                kind.find(assetFilter_) == std::string_view::npos) {
                continue;
            }
            const assets::AssetState st = assets_->state(id);
            assetRows.push_back({.id = id,
                                 .path = path,
                                 .kind = kind,
                                 .state = st == assets::AssetState::Ready     ? "ready"
                                          : st == assets::AssetState::Loading ? "loading"
                                                                              : "failed",
                                 .refs = assets_->refCount(id),
                                 .reloadable = !assets_->inMemory(id),
                                 .failed = st == assets::AssetState::Failed});
        }
        std::stable_sort(assetRows.begin(), assetRows.end(),
                         [](const auto& a, const auto& b) { return a.failed && !b.failed; });
    }
    // Physics (M10.3): the selection's body.
    std::string bodyText;
    if (physicsPanel_ && selected_ != entt::null) {
        if (const auto* body = scene_->registry().try_get<physics::Body>(selected_)) {
            const auto* t = scene_->registry().try_get<scene::Transform>(selected_);
            bodyText = std::format("{}: z {:.2f}, vz {:.2f}, ground {:.2f}{}\nvelocity ({:.1f}, "
                                   "{:.1f}), height {:.0f}, "
                                   "step up {:.0f}",
                                   scene::entityLabel(scene_->registry(), selected_),
                                   t != nullptr ? t->z : 0.0f, body->vz, body->groundZ,
                                   body->onGround ? " (on ground)" : "", body->velocity.x,
                                   body->velocity.y, body->height, body->stepUp);
        }
    }
    std::uint32_t muteRequest = editor::kNoEntity;
    std::uint32_t soloRequest = editor::kNoEntity;
    std::uint32_t lightSelect = editor::kNoEntity;
    std::uint32_t reloadRequest = editor::kNoEntity;
    std::optional<glm::ivec2> clicked;
    std::vector<std::string> luaLines;
    overlay_->render({
        .stats = &frameStats_,
        .totalSteps = loop_.stepCount(),
        .fixedDt = loop_.fixedDt(),
        .timeScale = loop_.timeScale(),
        .alpha = alpha,
        .gfx =
            {
                .buffers = live(gfx::ObjectKind::Buffer),
                .vertexArrays = live(gfx::ObjectKind::VertexArray),
                .textures = live(gfx::ObjectKind::Texture),
                .framebuffers = live(gfx::ObjectKind::Framebuffer),
                .programs = live(gfx::ObjectKind::Program),
                .stateIssued = state.issued,
                .stateSkipped = state.skipped,
                .debugOutput = gfx::debugOutputEnabled(),
                .glErrors = gfx::debugCounters().errors,
            },
        .output =
            {
                .layout = layout_,
                .base = desc_.render.resolution,
                .window = window_->pixelSize(),
                .scaleMode = &scaleMode_,
            },
        .camera =
            {
                .position = camera_.position,
                .view = cameraView_,
                .mode = &camera_.mode,
            },
        .atlas = atlas_->stats(),
        .batcher =
            {
                .sprites = renderStats_.sprites,
                .culled = renderStats_.culled,
                .quads = renderStats_.quads,
                .drawCalls = renderStats_.drawCalls,
                .instanceCapacity = renderStats_.instanceCapacity,
                .instanceGrowths = renderStats_.instanceGrowths,
                .overlayQuads = renderStats_.overlayQuads,
                .translucentQuads = renderStats_.translucentQuads,
                .particles = renderStats_.particles,
                .terrainChunks = renderStats_.terrainChunks,
                .terrainQuads = renderStats_.terrainQuads,
                .nearMin = depthRange_.nMin,
                .nearMax = depthRange_.nMax,
            },
        .physics =
            {
                .bodies = scene_->physics().bodyCount(),
                .triggers = scene_->physics().sensorCount(),
                .wallShapes = scene_->physics().wallShapeCount(),
                .draw = &drawPhysics_,
                .lines = lines,
                .labels = labels,
                .selectedBody = bodyText,
            },
        .render =
            {
                .passes = passRows,
                .view = &debugViewIndex,
                .problem = passProblem_,
                .lights = renderStats_.lights,
                .lightSprites = renderStats_.lightSprites,
            },
        .environment =
            {
                .environment = &scene_->environment(),
                .open = &environmentPanel_,
                .savedJson = &savedEnvironment_,
                .save = &saveEnvironmentRequest,
                .path = environmentPath_,
            },
        .viewport =
            {
                .open = &viewportPanel_,
                .texture = output_->targetTexture().id(),
                .textureSize = output_->targetSize(),
                .viewPos = glm::ivec2(cameraView_.margin),
                .viewSize = layout_.targetSize,
                .clicked = &clicked,
                .selection = selection,
                .selectionText = selectionText,
            },
        .console = {.open = &consolePanel_, .luaLines = scripts_ ? &luaLines : nullptr},
        .entities =
            {
                .open = &entitiesPanel_,
                .rows = rows,
                .total = total,
                .filter = &entityFilter_,
                .selected = selectedId,
                .select = &selectRequest,
                .destroy = &destroyRequest,
                .prefabPath = &spawnPath_,
                .spawn = &spawnRequest,
                .message = editorMessage_,
            },
        .inspector =
            {
                .open = &inspectorPanel_,
                .title = inspectorTitle,
                .components = components,
                .edits = &edits,
                .prefabPath = &savePrefabPath_,
                .save = &saveRequest,
            },
        .panels =
            {
                .profiler = &profilerPanel_,
                .render = &renderPanel_,
                .physics = &physicsPanel_,
                .lights = &lightsPanel_,
                .assets = &assetsPanel_,
                .database = &databasePanel_,
            },
        .timings = timings,
        .lights =
            {
                .rows = lightRows,
                .solo = soloLight_ == entt::null
                            ? editor::kNoEntity
                            : static_cast<std::uint32_t>(entt::to_integral(soloLight_)),
                .mute = &muteRequest,
                .soloToggle = &soloRequest,
                .select = &lightSelect,
                .gizmos = &lightGizmos_,
            },
        .assets =
            {
                .rows = assetRows,
                .pending = assets_->pendingCount(),
                .filter = &assetFilter_,
                .reload = &reloadRequest,
            },
        .database = {.open = &databasePanel_,
                     .db = databasePanel_ && !records_.types().empty() ? &recordDb() : nullptr},
        .note = overlayNote_,
    });
    if (clicked) selected_ = pickEntity(*clicked).value_or(entt::null);
    for (const std::string& line : luaLines) runConsoleLine(line);
    if (muteRequest != editor::kNoEntity) muteLight(static_cast<entt::entity>(muteRequest));
    if (soloRequest != editor::kNoEntity) soloLight(static_cast<entt::entity>(soloRequest));
    if (lightSelect != editor::kNoEntity) selectRequest = lightSelect;
    if (reloadRequest != editor::kNoEntity && assets_->reload(reloadRequest)) {
        editorMessage_ = "reloading " + assets_->path(reloadRequest);
    }
    EditorRequests requests{.select = selectRequest,
                            .destroy = destroyRequest,
                            .spawn = spawnRequest,
                            .savePrefab = saveRequest,
                            .saveEnvironment = saveEnvironmentRequest,
                            .edits = {}};
    for (editor::FieldEdit& e : edits) {
        requests.edits.push_back({std::move(e.component), std::move(e.field), std::move(e.value)});
    }
    applyEditorRequests(std::move(requests));
    // Apply what the panel changed: the view, and pass toggles that keep the list valid.
    debugView_ =
        static_cast<render::DebugView>(std::clamp(debugViewIndex, 0, render::kDebugViewCount - 1));
    for (const editor::RenderPassRow& row : passRows) {
        render::Pass* pass = pipeline_.find(row.name);
        if (pass == nullptr || pass->enabled() == row.enabled) continue;
        std::string why;
        if (setPassEnabled(row.name, row.enabled, &why))
            passProblem_.clear();
        else
            passProblem_ = why;
    }
    // ImGui's OpenGL3 backend sets GL state behind the cache's back.
    gfx::state::invalidate();
}
#else
bool Engine::handleEvent(const SDL_Event& event) {
    platform::applyInputEvent(event, devices_);
    return false;
}

bool Engine::overlayVisible() const {
    return false;
}

bool Engine::editorPanelDrawn(std::string_view /*title*/) const {
    return false;
}

void Engine::setOverlayVisible(bool /*visible*/) {}

std::uint64_t Engine::overlayFrameCount() const {
    return 0;
}

void Engine::renderOverlay(double /*alpha*/) {}
#endif

void Engine::startRecording() {
    recording_.emplace(scene_->input().bindings());
}

input::InputRecording Engine::stopRecording() {
    input::InputRecording r = recording_ ? std::move(*recording_) : input::InputRecording{};
    recording_.reset();
    return r;
}

void Engine::playRecording(input::InputRecording recording) {
    replay_ = std::move(recording);
    replayNext_ = 0;
}

std::uint64_t Engine::lastTargetHash() const {
    if (lastTarget_.pixels.empty()) return 0;
    return fnv1a64(lastTarget_.pixels);
}

void Engine::fixedUpdate(double dt) {
    // Input edges are latched per step (§7.1), then the phases and events run (§7.3, §7.4).
    input::Input& in = scene_->input();
    if (replay_ && replayNext_ < replay_->size()) {
        in.replay(replay_->actionNames(), replay_->axisNames(), replay_->frame(replayNext_++));
        devices_.clearEdges();
    } else {
        replay_.reset(); // played out: the devices take over
        in.latch(devices_);
    }
    if (recording_)
        recording_->append(in.capture(recording_->actionNames(), recording_->axisNames()));

    // A pending transition midpoint runs before anything else in the step (M9.6).
    if (transition_.midpointPending) {
        transition_.midpointPending = false;
        transition_.midpointDone = true;
        auto midpoint = std::move(transition_.midpoint);
        if (midpoint) midpoint(*this);
    }

    // Menus take this step's input; the world then sees none (M9.6).
    const float fdt = static_cast<float>(dt);
    if (!uiStack_.empty()) {
        if (const ui::Theme* theme = uiTheme()) {
            ui::UiInput uin = ui::uiInputFrom(scene_->input(), navRepeat_, fdt, uiActions_);
            if (const auto p = cursorTargetPixel()) uin.mouse = *p - cameraView_.margin;
            uin.click = scene_->input().pressed(uiActions_.click);
            uiStack_.update(uin, *theme, {.size = layout_.targetSize});
            playUiSounds(uiStack_.sounds());
        }
        scene_->input().reset();
    }
    uiTweens_.step(scene_->registry(), fdt);
    stepTransition(fdt);

    if (!uiStack_.worldPaused()) {
        scene_->setViewCentre(camera_.position); // used while the scene's camera follows nothing
        scene_->step(fdt);
        world_.advance(static_cast<double>(fdt)); // the world clock (§15.1)
    }
    if (fixedUpdateHook_) fixedUpdateHook_(dt);
}

DebugSprite billboardSprite(glm::vec3 foot, glm::ivec2 pivot, const render::AtlasRegion& region) {
    return {.pos = render::billboardSpritePos(foot, pivot),
            .region = region,
            .plane = billboardPlaneAtFoot(foot),
            .kind = render::SurfaceKind::Upright};
}

DebugSprite flatSprite(glm::ivec2 pos, float z, const render::AtlasRegion& region) {
    return {.pos = pos, .region = region, .plane = flatPlane(z), .kind = render::SurfaceKind::Flat};
}

DebugSprite southFaceSprite(glm::ivec2 pos, float y0, const render::AtlasRegion& region) {
    return {.pos = pos,
            .region = region,
            .plane = southFacePlane(y0),
            .kind = render::SurfaceKind::Upright};
}

DebugSprite eastFaceSprite(glm::ivec2 pos, float x0, const render::AtlasRegion& region) {
    return {.pos = pos,
            .region = region,
            .plane = eastFacePlane(x0),
            .kind = render::SurfaceKind::Upright};
}

std::array<DebugSprite, 3> blockProp(glm::vec3 corner, glm::ivec3 footprint,
                                     const render::AtlasRegion& top,
                                     const render::AtlasRegion& south,
                                     const render::AtlasRegion& east) {
    const float w = float(footprint.x), d = float(footprint.y), h = float(footprint.z);
    // The image's top-left corner: the box's top (north) vertex is at column d, row 0.
    const glm::ivec2 pos =
        snapToPixel({corner.x, corner.y, corner.z + h}) - glm::ivec2(footprint.y, 0);
    return {flatSprite(pos, corner.z + h, top), southFaceSprite(pos, corner.y + d, south),
            eastFaceSprite(pos, corner.x + w, east)};
}

std::optional<glm::ivec2> Engine::cursorTargetPixel() const {
    const std::optional<glm::vec2> mouse = window_->mousePixel();
    if (!mouse) return std::nullopt;
    const glm::ivec2 p{glm::floor(render::windowToTarget(layout_, *mouse + 0.5f))};
    if (p.x < 0 || p.y < 0 || p.x >= layout_.targetSize.x || p.y >= layout_.targetSize.y) {
        return std::nullopt;
    }
    return p + cameraView_.margin;
}

void Engine::setTerrain(world::TileMap map, world::TerrainStyle style,
                        std::vector<render::AtlasRegion> tiles) {
    scene_->setMap(map); // the same map collides (§8.1)
    heightfield_->setTerrain(map); // and casts shadows (§9.8)
    terrain_.set(*batcher_, std::move(map), std::move(style), std::move(tiles));
}

bool Engine::loadMap(std::string_view path, scene::MapSpawnDesc desc) {
    assets::Handle<world::TiledMap> handle = assets_->loadNow<world::TiledMap>(path);
    if (handle.state() != assets::AssetState::Ready) return false;
    if (desc.assets == nullptr) desc.assets = assets_.get();
    mapDesc_ = desc;
    mapAsset_ = std::move(handle);
    mapRegions_.clear(); // a new map packs its tiles afresh
    applyMap(false);
    return true;
}

void Engine::applyMap(bool reload) {
    const world::TiledMap& tiled = *mapAsset_;
    world::BuiltMap built = world::buildTileMap(tiled);
    world::TerrainStyle style = scene::terrainStyleOf(tiled);
    // Tiles keep their atlas regions across reloads when the new pixels fit (§9.4).
    std::vector<render::AtlasRegion> regions(tiled.tiles.size());
    for (const world::TileId id : scene::drawnTiles(tiled, style)) {
        const assets::Image image = scene::tileImage(tiled, id);
        if (image.width <= 0 || image.height <= 0) continue;
        std::optional<render::AtlasRegion> placed;
        if (id < mapRegions_.size() && mapRegions_[id].size.x > 0) {
            placed = atlas_->replace(mapRegions_[id], image);
        }
        if (!placed) placed = atlas_->add(image);
        if (placed) {
            regions[id] = *placed;
        } else {
            log::warn("{}: tile {} does not fit the atlas", tiled.path, id);
        }
    }
    mapRegions_ = regions;

    // Entities of the previous version go first, then the new terrain, its walls and objects.
    // On a reload, objects that are still in the map keep where they are now (the hero walking
    // around while the map is edited), matched by their persistent id.
    std::vector<std::pair<scene::PersistentId, glm::vec3>> kept;
    for (const entt::entity e : mapInstance_.entities) {
        if (!scene_->registry().valid(e)) continue;
        if (reload) {
            const auto* id = scene_->registry().try_get<scene::PersistentId>(e);
            const auto* t = scene_->registry().try_get<scene::Transform>(e);
            if (id && t && !scene_->registry().all_of<scene::SegmentProp>(e)) {
                kept.emplace_back(*id, glm::vec3(t->x, t->y, t->z));
            }
        }
        scene_->registry().destroy(e);
    }
    mapInstance_ = {};
    setTerrain(std::move(built.map), std::move(style), std::move(regions));
    mapInstance_ = scene::instantiateMap(*scene_, tiled, built.colliders, mapDesc_);
    for (const entt::entity e : mapInstance_.entities) {
        const auto* id = scene_->registry().try_get<scene::PersistentId>(e);
        if (id == nullptr) continue;
        for (const auto& [old, pos] : kept) {
            if (old.map == id->map && old.object == id->object) {
                scene_->teleport(e, pos);
                break;
            }
        }
    }
    // The world state's record of this map (§15.1): objects removed for good stay gone, changed
    // fields keep their values, persistent spawns come back.
    const std::uint32_t mapId = scene::mapIdOf(tiled.path);
    const scene::PrefabContext ctx{.assets = assets_.get(), .keep = nullptr};
    world_.applyDelta(*scene_, mapId, ctx);
    std::erase_if(mapInstance_.entities,
                  [this](entt::entity e) { return !scene_->registry().valid(e); });
    if (const rpg::MapDelta* delta = world_.delta(mapId)) {
        for (const auto& spawn : delta->spawned) {
            std::string why;
            const entt::entity e = spawnPrefab(spawn.prefab, spawn.pos, &why);
            if (e == entt::null) {
                log::error("{}: {}", tiled.path, why);
                continue;
            }
            mapInstance_.entities.push_back(e);
        }
    }
    if (reload) log::info("{}: map reloaded", tiled.path);
}

std::size_t Engine::pollHotReload() {
    std::size_t changed = assets_->pollChanges().size();
    // Shaders: a file under shaders/ in the asset folders overrides the built-in source.
    std::map<std::string, std::int64_t> stamps;
    for (const std::string& file : batcher_->shaderFiles()) {
        stamps[file] = assets_->vfs().modifiedTime("shaders/" + file).value_or(-1);
    }
    if (shaderStamps_.empty()) {
        shaderStamps_ = stamps; // the first poll records the starting point
        if (std::any_of(stamps.begin(), stamps.end(),
                        [](const auto& s) { return s.second >= 0; })) {
            reloadShaders();
            ++changed;
        }
    } else if (stamps != shaderStamps_) {
        shaderStamps_ = stamps;
        reloadShaders();
        ++changed;
    }
    syncStrings();
    changed += strings_.reloadChanged(assets_->vfs()).size();
    changed += records_.reloadChanged(assets_->vfs(), assets_.get()).size();
#if OBSKUR_SCRIPTING
    if (scripts_) changed += scripts_->reloadChanged();
#endif
    return changed;
}

bool Engine::runConsoleLine(std::string_view line) {
    log::info("> {}", line);
#if OBSKUR_SCRIPTING
    if (!scripts_) return false;
    std::string out;
    const bool ok = scripts_->repl(line, &out);
    if (!out.empty()) {
        if (ok) {
            log::info("{}", out);
        } else {
            log::error("{}", out);
        }
    }
    return ok;
#else
    log::error("no Lua in this build");
    return false;
#endif
}

bool Engine::reloadShaders() {
    const assets::Vfs& vfs = assets_->vfs();
    const gfx::ShaderLoader override = [&vfs](std::string_view path) {
        const std::string file = "shaders/" + std::string(path);
        return vfs.exists(file) ? vfs.readText(file) : std::nullopt;
    };
    std::string error;
    if (!batcher_->reloadShaders(override, &error)) {
        log::error("shaders: reload failed; keeping the current programs:\n{}", error);
        return false;
    }
    log::info("shaders: reloaded");
    return true;
}

void Engine::terrainCellChanged(glm::ivec2 cell) {
    terrain_.rebuildAround(*batcher_, cell);
    // The scene's copy of the map follows, and its walls are rebuilt.
    const world::TileMap* map = terrain_.map();
    world::TileMap& sim = scene_->mapForEdit();
    if (map == nullptr || !map->contains(cell) || !sim.contains(cell)) return;
    for (int f = 0; f < std::min(map->floorCount(), sim.floorCount()); ++f) {
        sim.setLevel(cell, map->level(cell, f), f);
        sim.setShape(cell, map->shape(cell, f), f);
        sim.setTerrain(cell, map->terrain(cell, f), f);
    }
    scene_->mapCellChanged(cell);
    heightfield_->terrainChanged(scene_->map(), cell);
}

void Engine::buildPipeline() {
    using render::FunctionPass;
    // Pass 1 (§9.5): opaque quads and terrain chunks into the G-buffer.
    pipeline_.add(std::make_unique<FunctionPass>(
        "gbuffer", std::vector<std::string>{}, std::vector<std::string>{"A", "N", "E", "Depth"},
        [this] {
            const gfx::DebugGroup group("gbuffer");
            gbuffer_->beginGeometry(desc_.clearColor);
            for (const DebugRect& r : debugRects_) {
                // World to framebuffer, then top-left, y-down to GL's bottom-left origin.
                const glm::ivec2 pos = r.pos - frameOrigin_;
                gfx::fillRect({pos.x, frameTarget_.y - pos.y - r.size.y}, r.size, r.color);
            }
            drawSprites({.target = frameTarget_,
                         .origin = frameOrigin_,
                         .depth = depthRange_,
                         .timeMs = frameTimeMs_,
                         .wind = &frameWind_,
                         .palette = &framePalette_,
                         .reveal = frameRevealOn_ ? &frameReveal_ : nullptr},
                        frameAlpha_);
            renderStats_.drawCalls = gfx::drawCounters().drawCalls; // the game's draws only
            gatherBackdrops();
            gbuffer_->backdrops(frameBackdrops_, atlas_->texture());
        }));
    // The shadow heightfield (§9.8, M6.3): terrain columns and occluder footprints around the
    // camera, top-down.
    pipeline_.add(std::make_unique<FunctionPass>("heightfield", std::vector<std::string>{},
                                                 std::vector<std::string>{"H"},
                                                 [this] { updateHeightfield(); }));
    // Shadows (§9.8): S.r, blob shadows under entities (M6.1); S.g, sprite silhouettes along
    // the sun (M6.2), which the lighting pass applies to the sun's light.
    pipeline_.add(std::make_unique<FunctionPass>(
        "shadows", std::vector<std::string>{"Depth", "H"}, std::vector<std::string>{"S"}, [this] {
            gatherShadows();
            const scene::Environment& env = scene_->zonedEnvironment();
            gbuffer_->shadows(frameBlobs_, frameLightView(), frameSilhouettes_, &atlas_->texture(),
                              scene::keyLightDirection(env), env.lit && env.terrainShadows);
        }));
    // Pass 3: the scene's environment (§9.7), or neutral light while it is unlit.
    pipeline_.add(std::make_unique<FunctionPass>(
        "lighting", std::vector<std::string>{"A", "N", "Depth", "S", "H"},
        std::vector<std::string>{"L"}, [this] {
            const scene::Environment& env = scene_->zonedEnvironment();
            if (!env.lit) {
                gbuffer_->fillLight(glm::vec3(1.0f)); // the art as drawn (§9.11)
                return;
            }
            gatherLights();
            const render::LightView view = frameLightView();
            const float cloudPeriod = 256.0f * std::max(env.cloudScale, 1.0f);
            gbuffer_->light({.sky = scene::skyLight(env),
                             .ground = scene::groundLight(env),
                             .sunDirection = scene::keyLightDirection(env),
                             .sun = scene::keyLight(env),
                             .wrap = env.sunWrap,
                             .clouds = {.cover = std::clamp(env.cloudCover, 0.0f, 1.0f),
                                        .strength = std::clamp(env.cloudStrength, 0.0f, 1.0f),
                                        .height = env.cloudHeight,
                                        .scale = env.cloudScale,
                                        .softness = env.cloudSoftness,
                                        .offset = scene::windOffset(env, atmosphereSeconds(),
                                                                    env.cloudSpeed, cloudPeriod)},
                             .wetness = env.wetness,
                             .wetSpecular = env.wetSpecular,
                             .waterGlint = std::clamp(env.waterGlint, 0.0f, 1.0f),
                             .waterSky = std::max(env.waterSky, 0.0f),
                             .time = static_cast<float>(std::fmod(atmosphereSeconds(), 4096.0))},
                            frameLights_, view);
        }));
    // Light sprites (§9.7, M5.7): hand-drawn light added into L.
    pipeline_.add(std::make_unique<FunctionPass>(
        "light sprites", std::vector<std::string>{"A", "Depth", "L"}, std::vector<std::string>{"L"},
        [this] {
            if (!scene_->zonedEnvironment().lit) return;
            gbuffer_->lightSprites(frameLightSprites_, atlas_->texture(), frameLightView());
        }));
    // Pass 4: C = A · L · S + E, linear.
    pipeline_.add(std::make_unique<FunctionPass>(
        "composite", std::vector<std::string>{"A", "L", "E", "S", "N"},
        std::vector<std::string>{"C"}, [this] {
            const scene::Environment& env = scene_->zonedEnvironment();
            gbuffer_->composite({.bands = env.lit ? env.lightBands : 0,
                                 .dither = env.bandDither,
                                 .origin = frameOrigin_},
                                env.lit ? env.wetness : 0.0f);
        }));
    // Pass 5, reflections (§11, M8.5): reflective sprites mirrored onto the water in C.
    pipeline_.add(std::make_unique<FunctionPass>(
        "reflections", std::vector<std::string>{"C", "A", "Depth"}, std::vector<std::string>{"C"},
        [this] {
            if (renderList_.quads(render::Layer::Reflection).empty()) return;
            const gfx::DebugGroup group("reflections");
            const scene::Environment& env = scene_->zonedEnvironment();
            gbuffer_->beginTranslucent();
            const gfx::TextureArray* const textures[] = {&atlas_->texture()};
            const double turns = atmosphereSeconds() * double(env.rippleHz);
            const glm::vec3 water{scene::srgbToLinear(env.waterColor.r),
                                  scene::srgbToLinear(env.waterColor.g),
                                  scene::srgbToLinear(env.waterColor.b)};
            batcher_->drawReflections(
                renderList_, textures,
                {.target = frameTarget_,
                 .origin = frameOrigin_,
                 .depth = depthRange_,
                 .timeMs = frameTimeMs_,
                 .wind = nullptr,
                 .palette = &framePalette_},
                frameTranslucentLight(),
                {.albedo = &gbuffer_->albedo(),
                 .depthTexture = &output_->depthTexture(),
                 .strength = std::clamp(env.reflectStrength, 0.0f, 1.0f),
                 .fade = std::clamp(env.reflectFade, 0.0f, 1.0f),
                 .depth = std::max(env.reflectDepth, 0.0f),
                 .tint = std::clamp(env.reflectTint, 0.0f, 1.0f),
                 .waterColor = water,
                 .ripple = {std::max(env.rippleAmplitude, 0.0f), env.rippleLength,
                            static_cast<float>(turns - std::floor(turns))}});
            renderStats_.reflectionQuads = batcher_->stats().reflectionQuads;
        }));
    // Translucent quads blend over C, far to near, lit per instance (§9.9).
    pipeline_.add(std::make_unique<FunctionPass>(
        "translucent", std::vector<std::string>{"C", "Depth"}, std::vector<std::string>{"C"},
        [this] {
            if (renderList_.quads(render::Layer::Translucent).empty()) return;
            const gfx::DebugGroup group("translucent");
            gbuffer_->beginTranslucent();
            const gfx::TextureArray* const textures[] = {&atlas_->texture()};
            const gfx::TextureArray* const emissive[] = {&atlas_->emissiveTexture()};
            const render::TranslucentLight light = frameTranslucentLight();
            batcher_->drawTranslucent(renderList_, textures,
                                      {.target = frameTarget_,
                                       .origin = frameOrigin_,
                                       .depth = depthRange_,
                                       .timeMs = frameTimeMs_,
                                       .wind = &frameWind_,
                                       .palette = &framePalette_},
                                      light, emissive);
            renderStats_.translucentQuads = batcher_->stats().translucentQuads;
        }));
    // Pass 7, atmosphere (§9.10, M7.4, M7.5): height fog over C, from the opaque depth, then
    // the light shafts.
    pipeline_.add(std::make_unique<FunctionPass>(
        "atmosphere", std::vector<std::string>{"C", "Depth"}, std::vector<std::string>{"C"},
        [this] {
            const scene::Environment& env = scene_->zonedEnvironment();
            if (!env.lit) return;
            gatherShafts();
            gbuffer_->lightShafts(frameShafts_, frameLightView(),
                                  static_cast<float>(std::fmod(atmosphereSeconds(), 4096.0)));
            if (env.fogDensity <= 0.0f) return;
            const float period = 256.0f * std::max(env.fogNoiseScale, 1.0f);
            gbuffer_->fog({.color = scene::fogLight(env),
                           .height = env.fogHeight,
                           .density = env.fogDensity,
                           .max = env.fogMax,
                           .noise = env.fogNoise,
                           .scale = env.fogNoiseScale,
                           .offset = scene::windOffset(env, atmosphereSeconds(), 1.0f, period),
                           .bands = env.fogBands},
                          frameLightView());
        }));
    // Pass 8, bloom (§9.5, M7.6): emissive halos, banded, added into C.
    pipeline_.add(std::make_unique<FunctionPass>(
        "bloom", std::vector<std::string>{"C", "E"}, std::vector<std::string>{"C"}, [this] {
            const scene::Environment& env = scene_->zonedEnvironment();
            if (!env.lit) return;
            gbuffer_->bloom({.intensity = env.bloomIntensity,
                             .threshold = env.bloomThreshold,
                             .bands = env.bloomBands,
                             .origin = frameOrigin_});
        }));
    // The render debug panel's buffer views (§9.12) replace C when one is chosen.
    pipeline_.add(std::make_unique<FunctionPass>(
        "debug view", std::vector<std::string>{"A", "N", "E", "L", "Depth", "H"},
        std::vector<std::string>{"C"},
        [this] { gbuffer_->debugView(debugView_, frameLightView(), &heightfield_->texture()); }));
    // C encoded to sRGB into the low-resolution target, which the upscale reads, graded, with
    // the vignette and in palette mode when those are on (§9.11).
    pipeline_.add(std::make_unique<FunctionPass>("resolve", std::vector<std::string>{"C"},
                                                 std::vector<std::string>{"Target"}, [this] {
                                                     output_->beginTarget(frameTarget_);
                                                     resolve();
                                                 }));
}

namespace {

// A light's colour in linear space, scaled.
glm::vec3 linearColor(glm::u8vec4 c, float scale) {
    return glm::vec3(scene::srgbToLinear(c.r), scene::srgbToLinear(c.g), scene::srgbToLinear(c.b)) *
           scale;
}

} // namespace

void Engine::resolve() {
    const scene::Environment& env = scene_->zonedEnvironment();
    render::ResolveView view{.origin = frameOrigin_};
    if (debugView_ == render::DebugView::Final) {
        view.gradeA = gradingLut(env.gradeLut);
        view.gradeB = gradingLut(env.gradeLutB);
        if (view.gradeA == nullptr && view.gradeB != nullptr) {
            view.gradeA = gradingLut(kIdentityLut); // B alone mixes with the identity
        }
        if (view.gradeB != nullptr && env.gradeBlend <= 0.0f) view.gradeB = nullptr;
        if (view.gradeB != nullptr && env.gradeBlend >= 1.0f) {
            view.gradeA = view.gradeB;
            view.gradeB = nullptr;
        }
        view.gradeBlend = std::clamp(env.gradeBlend, 0.0f, 1.0f);
        view.vignette = std::max(env.vignetteStrength, 0.0f);
        view.vignetteColor = glm::vec3(env.vignetteColor) / 255.0f;
        view.vignetteInner = env.vignetteInner;
        view.vignetteBands = env.vignetteBands;
        if (paletteOn_) {
            view.palette = &paletteLut_->texture();
            view.dither = paletteDither_;
        }
    }
    gbuffer_->resolve(view);
}

bool Engine::addGradingLut(std::string_view name, const assets::Image& strip, std::string* error) {
    const auto lut = render::lutFromStrip(strip, error);
    if (!lut) return false;
    gradingLuts_.insert_or_assign(
        std::string(name),
        gfx::Texture3D::create({.size = glm::ivec3(lut->size), .label = name}, lut->texels.data()));
    return true;
}

const gfx::Texture3D* Engine::gradingLut(std::string_view name) {
    if (name.empty()) return nullptr;
    auto it = gradingLuts_.find(name);
    if (it == gradingLuts_.end()) {
        std::string error;
        bool ok = false;
        if (name == kIdentityLut) {
            ok = addGradingLut(name, render::identityLutStrip(), &error);
        } else if (const auto bytes = assets_->vfs().read(name)) {
            if (const auto strip = assets::decodePng(*bytes, name)) {
                ok = addGradingLut(name, *strip, &error);
            } else {
                error = "not a PNG it can decode";
            }
        } else {
            error = "not found";
        }
        if (!ok) {
            log::warn("grading LUT {}: {}; grading with the identity", name, error);
            gradingLuts_.insert_or_assign(std::string(name), gfx::Texture3D{});
        }
        it = gradingLuts_.find(name);
    }
    return it->second ? &it->second : nullptr;
}

bool Engine::loadEnvironment(std::string_view path, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return false;
    }
    std::string why;
    const auto env = scene::environmentFromJson(*text, &why, &scene_->environment());
    if (!env) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return false;
    }
    scene_->environment() = *env;
    scene::applyCycle(scene_->environment());
    scene_->updateZones();
    environmentPath_ = std::string(path);
    return true;
}

bool Engine::writeAssetText(std::string_view path, std::string_view text, std::string* error) {
    const auto fail = [&](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    if (path.empty()) return fail("no path");
    std::filesystem::path real;
    if (const auto existing = assets_->vfs().resolve(path)) {
        real = *existing;
    } else if (!assets_->vfs().mounts().empty()) {
        real = assets_->vfs().mounts().back() / std::filesystem::path(std::string(path));
    } else {
        return fail("no asset folder is mounted");
    }
    std::error_code ec;
    std::filesystem::create_directories(real.parent_path(), ec);
    std::ofstream out(real, std::ios::binary | std::ios::trunc);
    if (!out) return fail(std::format("cannot write {}", real.string()));
    out << text;
    if (!out) return fail(std::format("cannot write {}", real.string()));
    log::info("saved {}", real.string());
    return true;
}

bool Engine::saveEnvironment(std::string_view path, std::string* error) {
    const std::string target = path.empty() ? environmentPath_ : std::string(path);
    if (target.empty()) {
        if (error != nullptr) *error = "no preset loaded: give a path";
        return false;
    }
    if (!writeAssetText(target, scene::environmentToJson(scene_->environment()), error))
        return false;
    environmentPath_ = target;
    return true;
}

entt::entity Engine::spawnPrefab(std::string_view path, glm::vec3 pos, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return entt::null;
    }
    std::string why;
    const auto prefab = scene::parsePrefab(*text, path, &why);
    if (!prefab) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return entt::null;
    }
    const entt::entity e =
        scene::instantiate(*scene_, *prefab, pos, {.assets = assets_.get(), .keep = nullptr});
    if (!scene_->registry().all_of<scene::Name>(e)) {
        std::string name = std::filesystem::path(std::string(path)).stem().string();
        scene_->registry().emplace<scene::Name>(e, scene::Name{std::move(name)});
    }
    return e;
}

bool Engine::savePrefab(entt::entity e, std::string_view path, std::string* error) {
    if (!scene_->registry().valid(e)) {
        if (error != nullptr) *error = "no such entity";
        return false;
    }
    const scene::Prefab prefab =
        scene::prefabFromEntity(scene_->registry(), e, path, assets_.get());
    return writeAssetText(path, scene::prefabToJson(prefab), error);
}

bool Engine::setPalette(const assets::Palette& palette, float dither) {
    if (palette.colors.empty() || palette.colors.size() > assets::kMaxPaletteColors) return false;
    paletteLut_->build(palette);
    paletteOn_ = true;
    paletteDither_ = dither;
    return true;
}

bool Engine::loadPalette(std::string_view path, float dither, std::string* error) {
    const auto text = assets_->vfs().readText(path);
    if (!text) {
        if (error != nullptr) *error = std::format("{}: not found", path);
        return false;
    }
    std::string why;
    const auto palette = assets::parsePalette(path, *text, &why);
    if (!palette) {
        if (error != nullptr) *error = std::format("{}: {}", path, why);
        return false;
    }
    return setPalette(*palette, dither);
}

render::TranslucentLight Engine::frameTranslucentLight() const {
    const scene::Environment& env = scene_->zonedEnvironment();
    render::TranslucentLight light{.lit = env.lit,
                                   .scene = {},
                                   .lightBuffer = gbuffer_->lightBuffer(),
                                   .lightCount = env.lit ? frameLights_.size() : 0};
    if (env.lit) {
        light.scene = {.sky = scene::skyLight(env),
                       .ground = scene::groundLight(env),
                       .sunDirection = scene::keyLightDirection(env),
                       .sun = scene::keyLight(env),
                       .wrap = env.sunWrap};
    }
    return light;
}

double Engine::atmosphereSeconds() const {
    // Simulation time, so the drift is the same however fast frames are drawn.
    return double(scene_->stepCount()) * loop_.fixedDt();
}

void Engine::gatherBackdrops() {
    // Backdrop layers (§9.10, M7.5): placed by parallax against the camera, farthest first.
    frameBackdrops_.clear();
    const auto& reg = scene_->registry();
    std::vector<std::pair<int, render::BackdropQuad>> layers;
    const double seconds = atmosphereSeconds();
    for (auto [e, b] : reg.view<const scene::Backdrop>().each()) {
        if (!b.enabled || b.image >= spriteImages_.size()) continue;
        const render::AtlasRegion& region = spriteImages_[b.image];
        if (region.size.x <= 0 || region.size.y <= 0) continue;
        // Wrapped to the image's size where it repeats, so the position stays small.
        const auto axis = [&](float offset, float parallax, float scroll, int origin, int size,
                              bool repeat) {
            double v =
                double(offset) - double(origin) * double(parallax) + double(scroll) * seconds;
            if (repeat) v = std::fmod(v, double(size));
            return static_cast<int>(std::floor(v));
        };
        const glm::ivec2 pos{
            axis(b.offset.x, b.parallax.x, b.scroll.x, frameOrigin_.x, region.size.x, b.repeatX),
            axis(b.offset.y, b.parallax.y, b.scroll.y, frameOrigin_.y, region.size.y, b.repeatY)};
        layers.push_back({b.order,
                          {.pos = pos,
                           .uv = region.pos,
                           .size = region.size,
                           .page = region.page,
                           .repeatX = b.repeatX,
                           .repeatY = b.repeatY,
                           .tint = glm::vec4(b.tint) / 255.0f}});
    }
    std::stable_sort(layers.begin(), layers.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [order, quad] : layers) {
        if (frameBackdrops_.size() == render::kMaxBackdrops) break;
        frameBackdrops_.push_back(quad);
    }
}

void Engine::gatherShafts() {
    // Light shafts (§9.10, M7.5): at the interpolated foot, faded with the sun.
    frameShafts_.clear();
    const scene::Environment& env = scene_->zonedEnvironment();
    const glm::vec3 sun = scene::sunLight(env);
    const float sunFade = std::clamp(std::max({sun.r, sun.g, sun.b}), 0.0f, 1.0f);
    const auto& reg = scene_->registry();
    for (auto [e, ls, t] : reg.view<const scene::LightShaft, const scene::Transform>().each()) {
        if (!ls.enabled || ls.intensity <= 0.0f) continue;
        const float fade = ls.followSun ? sunFade : 1.0f;
        if (fade <= 0.0f) continue;
        glm::vec3 foot{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            foot = p + (foot - p) * frameAlpha_;
        }
        const glm::vec2 s = project(foot) - glm::vec2(frameOrigin_);
        // Culled to the frame: the band spans its width and slant above the foot.
        const float reach = std::abs(ls.slant) * ls.length + ls.width;
        if (s.x + reach < 0.0f || s.x - reach > float(frameTarget_.x) || s.y < 0.0f ||
            s.y - ls.length > float(frameTarget_.y)) {
            continue;
        }
        if (frameShafts_.size() == render::kMaxLightShafts) break;
        frameShafts_.push_back({.foot = s,
                                .plane = foot.x + foot.y,
                                .width = ls.width,
                                .length = ls.length,
                                .slant = ls.slant,
                                .noise = ls.noise,
                                .bands = ls.bands,
                                .color = linearColor(ls.color, ls.intensity * fade)});
    }
}

render::LightView Engine::frameLightView() const {
    return {.origin = frameOrigin_,
            .depthRange = {depthRange_.nMin, depthRange_.nMax},
            .heightfield = &heightfield_->texture(),
            .heightfieldOrigin = heightfield_->origin()};
}

bool Engine::setPassEnabled(std::string_view name, bool enabled, std::string* why) {
    render::Pass* pass = pipeline_.find(name);
    if (pass == nullptr) {
        if (why != nullptr) *why = std::string("no pass named ") + std::string(name);
        return false;
    }
    const bool was = pass->enabled();
    pass->setEnabled(enabled);
    if (std::string problem = pipeline_.validate(); !problem.empty()) {
        pass->setEnabled(was);
        if (why != nullptr) *why = std::move(problem);
        return false;
    }
    return true;
}

double Engine::passMilliseconds(std::string_view name) const {
    const auto& passes = pipeline_.passes();
    for (std::size_t i = 0; i < passes.size(); ++i) {
        if (passes[i]->name() == name) return passTimers_.milliseconds(i);
    }
    return -1.0;
}

void Engine::updateHeightfield() {
    // Stamps each enabled Occluder at its interpolated foot (§9.8, M6.3), centred on the view.
    frameOccluders_.clear();
    const auto& reg = scene_->registry();
    for (auto [e, o, t] : reg.view<const scene::Occluder, const scene::Transform>().each()) {
        if (!o.enabled || o.top < o.bottom) continue;
        glm::vec3 foot{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            foot = p + (foot - p) * frameAlpha_;
        }
        const bool circle = o.shape == scene::OccluderShape::Circle;
        frameOccluders_.push_back({.centre = {foot.x, foot.y},
                                   .halfExtents = circle ? glm::vec2(o.radius) : o.halfExtents,
                                   .circle = circle,
                                   .bottom = foot.z + o.bottom,
                                   .top = foot.z + o.top});
        if (frameOccluders_.size() == render::kMaxOccluders) break;
    }
    // The world point on the ground plane at the frame's centre.
    const glm::vec2 s = glm::vec2(frameOrigin_) + glm::vec2(frameTarget_) * 0.5f;
    heightfield_->update({s.y + 0.5f * s.x, s.y - 0.5f * s.x}, frameOccluders_);
    renderStats_.occluders = frameOccluders_.size();
}

void Engine::gatherShadows() {
    // Blob shadows (§9.8, M6.1): a disc at the ground under each entity's interpolated foot.
    // Silhouettes (M6.2): the entity's sprite frame, sheared from the same foot and ground.
    frameBlobs_.clear();
    frameSilhouettes_.clear();
    const scene::Environment& env = scene_->zonedEnvironment();
    const glm::vec3 sun = scene::keyLightDirection(env);
    const bool sunUp = env.lit && sun.z >= 0.14f;
    const auto& reg = scene_->registry();
    const glm::vec2 target(frameTarget_);
    // The interpolated foot and the ground under it.
    const auto place = [&](entt::entity e, const scene::Transform& t) {
        glm::vec3 foot{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            foot = p + (foot - p) * frameAlpha_;
        }
        float ground = foot.z;
        if (const auto* body = reg.try_get<physics::Body>(e)) {
            ground = std::min(body->groundZ, foot.z);
        } else if (const auto z = world::groundZ(scene_->map(), {foot.x, foot.y}, foot.z + 0.01f)) {
            ground = *z;
        }
        return std::pair{foot, ground};
    };
    for (auto [e, blob, t] : reg.view<const scene::BlobShadow, const scene::Transform>().each()) {
        if (!blob.enabled || blob.radius <= 0.0f || blob.strength <= 0.0f) continue;
        const auto [foot, ground] = place(e, t);
        const scene::BlobSize size = scene::blobAtHeight(blob, foot.z - ground);
        const glm::vec3 centre{foot.x, foot.y, ground};
        const glm::vec2 s = project(centre) - glm::vec2(frameOrigin_);
        const glm::vec2 half = glm::vec2(1.415f, 0.708f) * size.radius + 1.0f;
        if (s.x + half.x <= 0.0f || s.y + half.y <= 0.0f || s.x - half.x >= target.x ||
            s.y - half.y >= target.y) {
            continue;
        }
        if (frameBlobs_.size() == render::kMaxBlobShadows) break;
        frameBlobs_.push_back({.centre = centre, .radius = size.radius, .strength = size.strength});
    }
    renderStats_.blobShadows = frameBlobs_.size();
    if (!sunUp) return;
    const auto view =
        reg.view<const scene::SilhouetteShadow, const scene::Sprite, const scene::Transform>();
    for (auto [e, sil, sprite, t] : view.each()) {
        if (!sil.enabled || sil.strength <= 0.0f || !sprite.visible) continue;
        if (sprite.image >= spriteImages_.size() || spriteImages_[sprite.image].size.x <= 0) {
            continue;
        }
        render::AtlasRegion region = spriteImages_[sprite.image];
        if (sprite.srcSize.x > 0 && sprite.srcSize.y > 0) {
            const glm::ivec2 lo = glm::clamp(sprite.srcPos, glm::ivec2(0), region.size);
            const glm::ivec2 hi = glm::clamp(sprite.srcPos + sprite.srcSize, lo, region.size);
            region.pos += lo;
            region.size = hi - lo;
            if (region.size.x <= 0 || region.size.y <= 0) continue;
        }
        const auto [foot, ground] = place(e, t);
        render::SilhouetteQuad q{.rect = {},
                                 .foot = foot,
                                 .ground = ground,
                                 .pivot = sprite.pivot,
                                 .size = region.size,
                                 .uv = region.pos,
                                 .page = region.page,
                                 .flipX = (sprite.flip & 1u) != 0,
                                 .strength = std::min(sil.strength, 1.0f)};
        q.rect = render::silhouetteBounds(q, sun, frameOrigin_);
        if (!render::visibleIn({q.rect.x, q.rect.y}, {q.rect.z, q.rect.w}, frameTarget_)) continue;
        if (frameSilhouettes_.size() == render::kMaxSilhouettes) break;
        frameSilhouettes_.push_back(q);
    }
    renderStats_.silhouettes = frameSilhouettes_.size();
}

void Engine::gatherLights() {
    // Point and spot lights (§9.7, roadmap M5.4), emitter slices and light sprites (M5.7):
    // interpolated like sprites and culled to their screen bounds, at most render::kMaxLights
    // and render::kMaxLightSprites.
    frameLights_.clear();
    frameLightSprites_.clear();
    const auto& reg = scene_->registry();
    const double seconds = atmosphereSeconds(); // simulation time
    const glm::vec2 target(frameTarget_);
    const auto footOf = [&](entt::entity e, const scene::Transform& t) {
        glm::vec3 pos{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            pos = p + (pos - p) * frameAlpha_;
        }
        return pos;
    };
    // Adds a point or spot light at pos; false once the buffer is full.
    const auto add = [&](const scene::Light& light, glm::vec3 pos, std::uint32_t seed) {
        const glm::vec2 s = project(pos) - glm::vec2(frameOrigin_);
        const glm::vec2 half = glm::vec2(1.415f, 1.225f) * light.radius;
        if (s.x + half.x <= 0.0f || s.y + half.y <= 0.0f || s.x - half.x >= target.x ||
            s.y - half.y >= target.y) {
            return true;
        }
        if (frameLights_.size() == render::kMaxLights) {
            if (!warnedLights_)
                log::warn("more than {} visible lights; the rest are skipped", render::kMaxLights);
            warnedLights_ = true;
            return false;
        }
        render::PointLight p;
        p.position = pos;
        p.radius = light.radius;
        p.color =
            linearColor(light.color, light.intensity * scene::flickerScale(light, seed, seconds));
        if (light.kind == scene::LightKind::Spot) {
            const float len = glm::length(light.direction);
            p.direction = len > 0.0f ? light.direction / len : glm::vec3(0.0f, 0.0f, -1.0f);
            const float outer = glm::radians(std::clamp(light.coneDegrees, 0.5f, 89.0f));
            const float inner = outer * (1.0f - std::clamp(light.softness, 0.0f, 1.0f));
            p.cosOuter = std::cos(outer);
            p.cosInner = std::cos(inner);
        }
        p.shadows = light.shadows;
        frameLights_.push_back(p);
        return true;
    };
    for (auto [e, light, t] : reg.view<const scene::Light, const scene::Transform>().each()) {
        if (!light.enabled || light.radius <= 0.0f || light.intensity <= 0.0f) continue;
        if (!add(light, footOf(e, t), static_cast<std::uint32_t>(entt::to_integral(e)))) break;
    }

    // Emitter slices: each `light:*` slice of an animated sprite's current frame is a point light
    // at the slice's pivot, in the sprite's billboard plane (§9.7, §13.2).
    if (const assets::AssetManager* assets = scene_->assets()) {
        const auto view =
            reg.view<const anim::Animator, const scene::Sprite, const scene::Transform>();
        for (auto [e, animator, sprite, t] : view.each()) {
            if (!sprite.visible || assets->state(animator.sheet) != assets::AssetState::Ready) {
                continue;
            }
            const anim::SpriteSheet& sheet = assets->get<anim::SpriteSheet>(animator.sheet);
            const int index = anim::currentFrame(animator, sheet);
            if (index < 0) continue;
            const anim::Frame& frame = sheet.frames[static_cast<std::size_t>(index)];
            std::uint32_t slot = 0;
            for (const anim::SliceRect& slice : frame.slices) {
                if (!slice.name.starts_with("light:")) continue;
                ++slot;
                const auto emitter = scene::parseEmitterLight(slice.data);
                if (!emitter) {
                    if (!warnedEmitters_)
                        log::warn("slice '{}' of {}: bad light data '{}'", slice.name, sheet.image,
                                  slice.data);
                    warnedEmitters_ = true;
                    continue;
                }
                // Screen offset from the foot texel; a flipped sprite mirrors it.
                float dx = float(slice.pivot.x - frame.pivot.x);
                if (animator.flip) dx = -dx;
                const float up = float(frame.pivot.y - slice.pivot.y);
                const glm::vec3 pos =
                    footOf(e, t) + glm::vec3(0.5f * dx, -0.5f * dx, emitter->height.value_or(up));
                const auto seed = static_cast<std::uint32_t>(entt::to_integral(e)) * 31u + slot;
                if (!add(emitter->light, pos, seed)) break;
            }
        }
    }

    // Light sprites: drawn like sprites, into L.
    for (auto [e, ls, t] : reg.view<const scene::LightSprite, const scene::Transform>().each()) {
        if (!ls.enabled || ls.intensity <= 0.0f) continue;
        if (ls.image >= spriteImages_.size() || spriteImages_[ls.image].size.x <= 0) continue;
        render::AtlasRegion region = spriteImages_[ls.image];
        if (ls.srcSize.x > 0 && ls.srcSize.y > 0) {
            const glm::ivec2 lo = glm::clamp(ls.srcPos, glm::ivec2(0), region.size);
            const glm::ivec2 hi = glm::clamp(ls.srcPos + ls.srcSize, lo, region.size);
            region.pos += lo;
            region.size = hi - lo;
            if (region.size.x <= 0 || region.size.y <= 0) continue;
        }
        const glm::vec3 foot = footOf(e, t);
        const glm::ivec2 pos =
            (ls.kind == scene::SpriteKind::Flat ? snapToPixel(foot) - ls.pivot
                                                : render::billboardSpritePos(foot, ls.pivot)) -
            frameOrigin_;
        if (!render::visibleIn(pos, region.size, frameTarget_)) continue;
        if (frameLightSprites_.size() == render::kMaxLightSprites) {
            if (!warnedLightSprites_)
                log::warn("more than {} visible light sprites; the rest are skipped",
                          render::kMaxLightSprites);
            warnedLightSprites_ = true;
            break;
        }
        frameLightSprites_.push_back({.rect = {pos, region.size},
                                      .uv = region.pos,
                                      .page = region.page,
                                      .flipX = false,
                                      .color = linearColor(ls.color, ls.intensity),
                                      .zMin = foot.z - ls.below,
                                      .zMax = foot.z + ls.above});
    }
    renderStats_.lights = frameLights_.size();
    renderStats_.lightSprites = frameLightSprites_.size();
}

void Engine::gatherReveal() {
    frameRevealOn_ = false;
    const entt::registry& reg = scene_->registry();
    entt::entity focus = entt::null;
    for (const auto [e, f, t] : reg.view<const fx::RevealFocus, const scene::Transform>().each()) {
        if (!f.enabled || f.radius <= 0.0f || f.strength <= 0.0f) continue;
        if (focus == entt::null || entt::to_integral(e) < entt::to_integral(focus)) focus = e;
    }
    if (focus == entt::null) return;
    const auto& f = reg.get<fx::RevealFocus>(focus);
    const auto& t = reg.get<scene::Transform>(focus);
    glm::vec3 foot{t.x, t.y, t.z};
    if (const auto* prev = reg.try_get<scene::PreviousTransform>(focus)) {
        foot = render::interpolate({prev->x, prev->y, prev->z}, foot, frameAlpha_);
    }
    const glm::ivec2 at = snapToPixel(foot) - frameOrigin_;
    frameReveal_ = {.centre = {float(at.x) + 0.5f, float(at.y) + 0.5f - f.height},
                    .radius = f.radius,
                    .strength = std::min(f.strength, 1.0f),
                    .nearness = foot.x + foot.y + foot.z};
    frameRevealOn_ = true;
}

void Engine::gatherPalette() {
    const fx::PaletteTables& tables = scene_->palette();
    framePalette_ = {};
    if (tables.cycles().empty() && tables.swaps().empty()) return;
    if (!paletteTexture_ || paletteRevision_ != tables.revision()) {
        std::vector<glm::u8vec4> texels(
            std::size_t(render::kPaletteTextureWidth * render::kPaletteTextureRows),
            glm::u8vec4(0));
        const auto at = [&](int x, int row) -> glm::u8vec4& {
            return texels[std::size_t(row * render::kPaletteTextureWidth + x)];
        };
        for (std::size_t c = 0; c < tables.cycles().size(); ++c) {
            const auto& keys = tables.cycles()[c].keys;
            for (std::size_t i = 0; i < keys.size() && i < fx::kMaxPaletteKeys; ++i)
                at(int(i), int(c)) = glm::u8vec4(keys[i], 255);
        }
        for (std::size_t s = 0; s < tables.swaps().size(); ++s) {
            const auto& pairs = tables.swaps()[s].pairs;
            for (std::size_t i = 0; i < pairs.size() && i < fx::kMaxPaletteKeys; ++i) {
                at(int(i), int(fx::kMaxCycleTables + s)) = glm::u8vec4(pairs[i].first, 255);
                at(int(i) + 16, int(fx::kMaxCycleTables + s)) = glm::u8vec4(pairs[i].second, 255);
            }
        }
        const glm::ivec2 size{render::kPaletteTextureWidth, render::kPaletteTextureRows};
        if (!paletteTexture_) {
            paletteTexture_ =
                gfx::Texture::create2D({.size = size, .label = "palette tables"}, texels.data());
        } else {
            paletteTexture_.upload({0, 0}, size, texels.data());
        }
        paletteRevision_ = tables.revision();
    }
    framePalette_.tables = &paletteTexture_;
    const double seconds = atmosphereSeconds();
    for (std::size_t c = 0; c < tables.cycles().size() && c < framePalette_.counts.size(); ++c) {
        const fx::PaletteCycle& cycle = tables.cycles()[c];
        framePalette_.counts[c] =
            static_cast<int>(std::min(cycle.keys.size(), fx::kMaxPaletteKeys));
        framePalette_.steps[c] = fx::cycleStep(cycle, seconds);
    }
}

void Engine::gatherWind() {
    // The wind field for ground cover (M8.3): the environment's wind and gust clock, and the
    // actors nearest the view's centre that bend cover (CoverBender, or dynamic bodies).
    const scene::Environment& env = scene_->zonedEnvironment();
    const double turns = atmosphereSeconds() * double(env.windGustHz);
    frameWind_ = {.wind = {env.windX, env.windY},
                  .gust = env.windGust,
                  .turns = static_cast<float>(turns - std::floor(turns)),
                  .scale = env.windGustScale,
                  .swayPer = env.windSway,
                  .benderCount = 0,
                  .benders = {}};
    const entt::registry& reg = scene_->registry();
    const glm::vec2 centre = glm::vec2(frameOrigin_) + 0.5f * glm::vec2(frameTarget_);
    struct Candidate {
        float distance;
        std::uint32_t id;
        glm::vec4 bender;
    };
    std::vector<Candidate> found;
    const auto consider = [&](entt::entity e, const scene::Transform& t, float radius) {
        glm::vec3 pos{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            pos = p + (pos - p) * frameAlpha_;
        }
        const glm::vec2 d = project(pos) - centre;
        found.push_back({d.x * d.x + d.y * d.y, static_cast<std::uint32_t>(entt::to_integral(e)),
                         glm::vec4(pos, radius)});
    };
    for (const auto [e, t, b] : reg.view<const scene::Transform, const fx::CoverBender>().each()) {
        if (b.enabled && b.radius > 0.0f) consider(e, t, b.radius);
    }
    for (const auto [e, t, body] : reg.view<const scene::Transform, const physics::Body>().each()) {
        if (body.dynamic && !reg.all_of<fx::CoverBender>(e)) consider(e, t, body.radius + 12.0f);
    }
    std::sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.id < b.id;
    });
    const std::size_t n = std::min<std::size_t>(found.size(), render::kMaxBenders);
    for (std::size_t i = 0; i < n; ++i) frameWind_.benders[i] = found[i].bender;
    frameWind_.benderCount = static_cast<int>(n);
}

void Engine::drawSprites(const render::QuadView& view, float alpha) {
    // Debug sprites first, in submission order, then the scene through extraction (§9.2).
    renderList_.clear();
    picks_.clear();
    frameArena_.reset();
    std::size_t culled = 0;
    for (const DebugSprite& s : debugSprites_) {
        const glm::ivec2 pos = s.pos - view.origin;
        if (!render::visibleIn(pos, s.region.size, view.target)) {
            ++culled;
            continue;
        }
        render::QuadInstance q =
            render::makeSpriteQuad(pos, s.region, s.flip, render::packTint(s.tint));
        render::setNearness(q, s.plane, s.kind, s.depthBias);
        if (s.depthOffset) q.flags |= render::kFlagDepthOffset;
        q.glow = render::glowCode(s.emissiveStrength);
        renderList_.add(q, 0, s.layer);
    }
    // The white texel pixel particles draw (M8.1), placed the first time a scene has particles
    // (an emitter's, or the weather's, M8.4).
    const auto hasWeather = [this] {
        for (const auto& pool : scene_->weather().pools)
            if (pool.size() > 0) return true;
        return false;
    };
    if (particlePixel_.size.x <= 0 &&
        (!scene_->registry().view<scene::ParticlePool>().empty() || hasWeather())) {
        const assets::Image white(1, 1, {255, 255, 255, 255});
        if (const auto placed = atlas_->add(white)) {
            particlePixel_ = *placed;
            if (atlas_->materialTexture().layers() > 0)
                atlas_->setMaterial(particlePixel_, assets::Image(1, 1, render::kNeutralMaterial));
            if (atlas_->emissiveTexture().layers() > 0)
                atlas_->setEmissive(particlePixel_, assets::Image(1, 1, {0, 0, 0, 0}));
        }
    }
    const render::ExtractStats extracted = render::extract(*scene_,
                                                           {.origin = view.origin,
                                                            .target = view.target,
                                                            .alpha = alpha,
                                                            .images = spriteImages_,
                                                            .texture = 0,
                                                            .pixel = particlePixel_,
                                                            .seconds = atmosphereSeconds(),
                                                            .picks = &picks_},
                                                           frameArena_, renderList_);
    // Terrain chunks first: static buffers, one draw per visible chunk (§10.4).
    terrain_.draw(*batcher_, atlas_->texture(), view, &atlas_->materialTexture(),
                  &atlas_->emissiveTexture());
    const gfx::TextureArray* const textures[] = {&atlas_->texture()};
    const gfx::TextureArray* const materials[] = {&atlas_->materialTexture()};
    const gfx::TextureArray* const emissive[] = {&atlas_->emissiveTexture()};
    batcher_->draw(renderList_, textures, view, materials, emissive);
    const render::QuadBatcherStats& b = batcher_->stats();
    renderStats_ = {
        .sprites = debugSprites_.size() + extracted.sprites,
        .culled = culled + extracted.culled,
        .sceneSprites = extracted.sprites,
        .particles = extracted.particles,
        .quads = b.quads,
        .drawCalls = 0,
        .instanceCapacity = b.capacity,
        .instanceGrowths = b.growths,
        .overlayQuads = renderList_.quads(render::Layer::Overlay).size(),
        .translucentQuads = 0,
        .reflectionQuads = 0,
        .terrainChunks = terrain_.stats().drawnChunks,
        .terrainQuads = terrain_.stats().drawnQuads,
        .lights = 0,
        .lightSprites = 0,
        .blobShadows = 0,
        .silhouettes = 0,
        .occluders = 0,
    };
}

bool Engine::renderAndPresent(double alpha, int steps) {
    // Real time since the previous frame was rendered: the frame time the overlay graphs.
    const std::uint64_t now = clock_.nowNs();
    frameStats_.record(static_cast<double>(now - lastRenderNs_) * 1e-9, steps);
    lastRenderNs_ = now;

    // State changes this frame, for the overlay.
    gfx::state::resetCounters();
    syncSpriteLayers();

    // The scale is recomputed every frame from the window's size in device pixels, so resizes
    // and moves between displays of different density need no event handling (§9.12).
    const glm::ivec2 size = window_->pixelSize();
    layout_ = render::computeOutputLayout(desc_.render.resolution, size, scaleMode_);

    {
        const gfx::DebugGroup group("game frame");
        // Zones blend into the environment at the focus (M8.8); updated per frame too, so
        // edits to the base show while the simulation is paused.
        scene_->updateZones();
        // Audio (M9.1, M9.2): the sources play, heard at the camera's focus, and the zones'
        // ambience, music, muffle and reverb follow it.
        if (audioSystem_) {
            const glm::vec2 focus = scene_->zoneFocus();
            audioSystem_->sync(scene_->registry(), *assets_, {focus, 0.0f});
            const float dt = lastAudioNs_ == 0 ? 0.0f : float(double(now - lastAudioNs_) * 1e-9);
            lastAudioNs_ = now;
            soundscape_->update(*scene_, *assets_, std::min(dt, 0.25f));
            audio_->pump();
        }
        // While the scene's camera follows an entity, it places the view (§4.7, §9.2).
        if (scene_->camera().target()) {
            camera_.position = scene_->camera().interpolate(static_cast<float>(alpha));
        }
        // The camera picks the framebuffer: the view, or the view plus the smooth margin (§4.7).
        // Screen shake (M12.7) moves the view by whole pixels without moving the camera.
        cameraView_ = render::snapCamera(
            render::cameraTopLeft(camera_.position + scene_->camera().shakeOffset(),
                                  layout_.targetSize),
            layout_.targetSize, camera_.mode);
        const glm::ivec2 target = cameraView_.framebufferSize;
        const glm::ivec2 origin = cameraView_.origin;
        output_->ensureTarget(target);
        gbuffer_->ensure(target, output_->depthTexture());
        depthRange_ = obskur::depthRange(float(origin.y), target.y, desc_.render.heightRange.x,
                                         desc_.render.heightRange.y);
        frameTarget_ = target;
        frameOrigin_ = origin;
        // The tile animation clock runs on fixed steps (1/60 s), so frames are reproducible.
        frameTimeMs_ = static_cast<int>(
            std::fmod(std::floor(atmosphereSeconds() * 1000.0 + 1e-6), double(0x40000000)));
        frameAlpha_ = static_cast<float>(alpha);
        gatherWind();
        gatherPalette();
        gatherReveal();
        gfx::resetDrawCounters();
        // GPU time per pass (§9.12): one timer slot per pass, rebuilt when the list grows.
        if (passTimers_.slots() != pipeline_.passes().size()) {
            passTimers_ = gfx::GpuTimers(pipeline_.passes().size());
        }
        passTimers_.beginFrame();
        const auto time = [this](std::size_t pass, bool begin) {
            if (begin)
                passTimers_.begin(pass);
            else
                passTimers_.end();
        };
        if (const std::string problem = pipeline_.execute(time); !problem.empty()) {
            log::warn("render pipeline: {}", problem);
        }
        if (options_.captureFrames) {
            lastTarget_ = output_->readTarget();
            lastTargetDepth_ = output_->readTargetDepth();
        }
    }

    // Pass 12 (§9.5), drawn first: the game UI into its own target, the view's size.
    uiOverlay_.clear();
    drawDamageNumbers();
    lastHud_ = {};
    if (hud_.enabled && uiStack_.empty()) {
        lastHud_ = drawRpgHud(uiOverlay_, defaultUiFont(), layout_.targetSize, scene_->registry(),
                              hud_, &scene_->input().bindings());
    }
    if (!scriptLine_.empty()) {
        drawScriptLine();
    } else if (uiStack_.empty()) {
        drawInteractPrompt();
    }
    if (!uiStack_.empty()) {
        if (const ui::Theme* theme = uiTheme()) uiStack_.draw(uiOverlay_, *theme);
    }
    render::TransitionDraw transitionDraw;
    if (transition_.active) {
        transitionDraw = {.mode = transition_.spec.kind == TransitionKind::Fade
                                      ? render::TransitionMode::Fade
                                  : transition_.spec.kind == TransitionKind::Dither
                                      ? render::TransitionMode::Dither
                                      : render::TransitionMode::Dissolve,
                          .amount = transition_.amount,
                          .colour = transition_.spec.colour};
    }
    uiRenderer_->render(ui_, layout_.targetSize, transitionDraw, &uiOverlay_);
    if (options_.captureFrames) lastUi_ = uiRenderer_->readTarget();

    // Pass 11 (§9.5): the target into the window; then pass 12 lays the UI over it without the
    // camera's sub-pixel shift, so it stays locked to the screen.
    output_->upscale(layout_, size, cameraView_);
    if (uiRenderer_->lastDraws() > 0) output_->overlay(layout_, size, uiRenderer_->target());

    // Pass 13 (§9.5): the editor draws at native resolution over the finished frame.
    renderOverlay(alpha);

    gfx::bindDefaultFramebuffer(); // read back the window
    if (options_.captureFrames) {
        lastFrame_ = gfx::readImage(size);
        for (std::size_t i = 3; i < lastFrame_.pixels.size(); i += 4) lastFrame_.pixels[i] = 255;
    }

    if (options_.verifyClear && frames_ == 0 && !verifyClear(*window_, desc_.clearColor)) {
        return false;
    }

    window_->swap();
    ++frames_;
    return true;
}

ui::TextureId Engine::uiTexture(const assets::Image& image) {
    return uiRenderer_->addTexture(image);
}

ui::FontFace Engine::uiFont(std::string_view path) {
    if (const auto it = uiFonts_.find(path); it != uiFonts_.end()) return it->second;
    const assets::Vfs& vfs = assets_->vfs();
    const auto text = vfs.readText(path);
    if (!text) return {};
    const std::string folder = [&] {
        const std::size_t slash = path.rfind('/');
        return slash == std::string_view::npos ? std::string{}
                                               : std::string(path.substr(0, slash + 1));
    }();
    const auto loadImage = [&](const std::string& name) -> std::optional<assets::Image> {
        const auto bytes = vfs.read(folder + name);
        if (!bytes) return std::nullopt;
        return assets::decodePng(*bytes, folder + name);
    };
    std::string error;
    std::optional<ui::Font> font;
    std::optional<assets::Image> page;
    if (path.ends_with(".json")) {
        page = loadImage(ui::gridFontImage(*text));
        if (page) font = ui::parseGridFont(*text, *page, &error);
    } else {
        font = ui::parseBmFont(*text, &error);
        if (font) page = loadImage(font->image);
    }
    if (!font || !page) {
        log::warn("ui font {}: {}", path, error.empty() ? "its page image did not load" : error);
        return {};
    }
    ui::FontFace face{.font = std::make_shared<const ui::Font>(std::move(*font)),
                      .texture = uiRenderer_->addTexture(*page, "ui font")};
    uiFonts_.emplace(std::string(path), face);
    return face;
}

std::optional<ui::Theme> Engine::loadUiTheme(std::string_view path) {
    const auto text = assets_->vfs().readText(path);
    if (!text) return std::nullopt;
    std::string error;
    auto theme = ui::parseTheme(*text, &error);
    if (!theme) {
        log::warn("ui theme {}: {}", path, error);
        return std::nullopt;
    }
    const auto texture = [this](const std::string& image) -> ui::TextureId {
        if (const auto it = uiImages_.find(image); it != uiImages_.end()) return it->second;
        const auto bytes = assets_->vfs().read(image);
        const auto decoded = bytes ? assets::decodePng(*bytes, image) : std::nullopt;
        if (!decoded) {
            log::warn("ui theme: cannot load {}", image);
            return ui::kWhiteTexture;
        }
        const ui::TextureId id = uiRenderer_->addTexture(*decoded, "ui theme");
        uiImages_.emplace(image, id);
        return id;
    };
    ui::resolveTheme(*theme, texture,
                     uiFont(theme->fontPath.empty() ? kDefaultUiFont : theme->fontPath));
    return theme;
}

void Engine::playUiSounds(std::span<const std::string> paths) {
    for (const std::string& path : paths) playSound(path, scene::AudioBus::Ui);
}

void Engine::playSound(std::string_view pathView, scene::AudioBus bus) {
    if (!audio_) return;
    const std::string path(pathView);
    auto it = uiSounds_.find(path);
    if (it == uiSounds_.end()) {
        auto bytes = assets_->vfs().read(path);
        it = uiSounds_
                 .emplace(path, bytes ? std::make_shared<const std::vector<std::uint8_t>>(
                                            std::move(*bytes))
                                      : nullptr)
                 .first;
    }
    if (!it->second) return;
    audio_->send(audio::Play{.voice = audio_->newVoice(), .data = it->second, .bus = bus});
}

const ui::Theme* Engine::uiTheme() {
    syncStrings(); // folders mounted after start bring their tables
    if (!uiTheme_ && !uiThemeTried_) {
        uiThemeTried_ = true;
        uiTheme_ = loadUiTheme(kDefaultUiTheme);
        uiFontLocale_.clear();
        applyLocale();
    }
    return uiTheme_ ? &*uiTheme_ : nullptr;
}

void Engine::transition(const Transition& t, std::function<void(Engine&)> midpoint) {
    transition_ = {};
    transition_.active = true;
    transition_.spec = t;
    transition_.midpoint = std::move(midpoint);
    if (t.kind == TransitionKind::Dissolve) {
        // The last rendered frame, cut to the view (the smooth camera's margin left out).
        const assets::Image full = output_->readTarget();
        const glm::ivec2 view = layout_.targetSize;
        const glm::ivec2 offset{cameraView_.margin, cameraView_.margin};
        assets::Image snap(view.x, view.y, {0, 0, 0, 255});
        for (int y = 0; y < view.y; ++y) {
            for (int x = 0; x < view.x; ++x) {
                if (x + offset.x < full.width && y + offset.y < full.height) {
                    snap.set(x, y, full.at(x + offset.x, y + offset.y));
                }
            }
        }
        uiRenderer_->setSnapshot(snap);
        transition_.amount = 1.0f;
        transition_.midpointPending = true;
    }
}

void Engine::stepTransition(float dt) {
    TransitionState& s = transition_;
    if (!s.active) return;
    const float total = std::max(s.spec.seconds, 1e-3f);
    s.elapsed += dt;
    if (s.spec.kind == TransitionKind::Dissolve) {
        // Covered by the snapshot at the start, uncovered at the end.
        s.amount = std::clamp(1.0f - s.elapsed / total, 0.0f, 1.0f);
    } else {
        const float half = total * 0.5f;
        if (s.elapsed < half) {
            s.amount = s.elapsed / half;
        } else {
            if (!s.midpointDone && !s.midpointPending) {
                s.midpointPending = true; // runs at the start of the next step, fully covered
                s.amount = 1.0f;
                return;
            }
            s.amount = std::clamp(1.0f - (s.elapsed - half) / half, 0.0f, 1.0f);
        }
    }
    if (s.elapsed >= total + 1e-5f && !s.midpointPending) {
        s.active = false;
        s.amount = 0.0f;
    }
}

std::optional<glm::vec3> Engine::spawnPoint(std::string_view name) const {
    if (const scene::SpawnPoint* s = mapInstance_.spawn(name)) return s->pos;
    return std::nullopt;
}

bool Engine::placeAtSpawn(entt::entity e, std::string_view name) {
    const auto p = spawnPoint(name);
    if (!p || !scene_->registry().valid(e)) return false;
    scene_->teleport(e, *p);
    return true;
}

void Engine::setSettings(const Settings& s) {
    settings_ = s;
    if (audio_) {
        audio_->send(audio::SetMasterVolume{.volume = s.masterVolume});
        for (const auto& [bus, volume] : {std::pair{scene::AudioBus::Music, s.musicVolume},
                                          std::pair{scene::AudioBus::Sfx, s.sfxVolume},
                                          std::pair{scene::AudioBus::Ambience, s.ambienceVolume},
                                          std::pair{scene::AudioBus::Ui, s.uiVolume}}) {
            audio_->send(audio::SetBusVolume{.bus = bus, .volume = volume});
        }
    }
    if (!options_.scaleMode) scaleMode_ = s.scaleMode;
    if (!options_.hidden) {
        if (window_->fullscreen() != s.fullscreen) window_->setFullscreen(s.fullscreen);
        window_->setVsync(s.vsync);
    }
    applyLocale();
}

data::RecordDb& Engine::recordDb() {
    if (!recordDb_ || recordDb_->types().size() != records_.types().size()) {
        const auto& mounts = assets_->vfs().mounts();
        recordDb_ = std::make_unique<data::RecordDb>(
            records_, assets_->vfs(), mounts.empty() ? std::filesystem::path(".") : mounts.back());
        recordDb_->validate();
    }
    return *recordDb_;
}

void Engine::syncStrings() {
    if (stringsRead_ && assets_->vfs().mounts() == stringsMounts_) return;
    stringsRead_ = true;
    stringsMounts_ = assets_->vfs().mounts();
    strings_.load(assets_->vfs());
    uiFontLocale_.clear();
    applyLocale();
}

bool Engine::setLocale(std::string_view locale) {
    syncStrings();
    if (!strings_.hasLocale(locale)) {
        log::warn("strings: no locale {}", locale);
        return false;
    }
    Settings s = settings_;
    s.locale = std::string(locale);
    setSettings(s);
    return true;
}

void Engine::applyLocale() {
    if (!settings_.locale.empty() && !strings_.setLocale(settings_.locale)) {
        strings_.setLocale(strings_.fallbackLocale());
    }
    // The locale's own UI font, or the theme's.
    if (!uiTheme_ || uiFontLocale_ == strings_.locale()) return;
    uiFontLocale_ = strings_.locale();
    const std::string font = strings_.info(strings_.locale()).font;
    uiTheme_->font = uiFont(!font.empty()                 ? std::string_view(font)
                            : !uiTheme_->fontPath.empty() ? std::string_view(uiTheme_->fontPath)
                                                          : kDefaultUiFont);
    // The font's coverage against the locale's text: a missing glyph is skipped when drawn.
    if (!uiTheme_->font) return;
    std::u32string missing;
    std::string firstKey;
    for (const std::string& key : strings_.keys()) {
        const std::string* text = strings_.find(strings_.locale(), key);
        if (text == nullptr) continue;
        const std::u32string m = ui::missingGlyphs(*uiTheme_->font.font, *text);
        for (const char32_t c : m) {
            if (missing.find(c) != std::u32string::npos) continue;
            if (missing.empty()) firstKey = key;
            missing += c;
        }
    }
    if (!missing.empty()) {
        log::warn("strings: the {} font lacks {} character(s) of locale {} (first in {}); name a "
                  "font for it in strings/locales.json",
                  font.empty() ? "UI" : font, missing.size(), strings_.locale(), firstKey);
    }
}

void Engine::setBindings(input::Bindings b) {
    bindings_ = std::move(b);
    scene_->input().setBindings(bindings_);
}

bool Engine::saveSettings() const {
    if (prefPath_.empty()) return false;
    const auto write = [](const std::filesystem::path& path, const std::string& text) {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << text;
        return static_cast<bool>(f);
    };
    const bool ok =
        write(std::filesystem::path(prefPath_) / "settings.json", settingsToJson(settings_)) &&
        write(std::filesystem::path(prefPath_) / "bindings.json", bindings_.toJson());
    if (!ok) log::warn("could not save settings to {}", prefPath_);
    return ok;
}

bool Engine::loadSettings() {
    if (prefPath_.empty()) return true;
    const auto read = [](const std::filesystem::path& path) -> std::optional<std::string> {
        std::ifstream f(path, std::ios::binary);
        if (!f) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    bool ok = true;
    if (const auto text = read(std::filesystem::path(prefPath_) / "settings.json")) {
        std::string error;
        if (const auto s = settingsFromJson(*text, &error)) {
            setSettings(*s);
        } else {
            log::warn("{}settings.json: {}", prefPath_, error);
            ok = false;
        }
    }
    if (const auto text = read(std::filesystem::path(prefPath_) / "bindings.json")) {
        std::string error;
        if (auto b = input::Bindings::fromJson(*text, &error)) {
            // Actions the engine added since the file was written keep their defaults.
            for (const input::ActionBinding& d : input::defaultBindings().actions) {
                const bool known = std::any_of(b->actions.begin(), b->actions.end(),
                                               [&](const auto& a) { return a.name == d.name; });
                if (!known) b->actions.push_back(d);
            }
            setBindings(std::move(*b));
        } else {
            log::warn("{}bindings.json: {}", prefPath_, error);
            ok = false;
        }
    }
    return ok;
}

std::optional<entt::entity> Engine::pickEntity(glm::ivec2 pixel) const {
    const render::TexelOpaque opaque = [this](int page, glm::ivec2 texel) {
        return atlas_->opaqueAt(page, texel);
    };
    const auto sprite = render::pickSprite(picks_, pixel, cameraView_.origin, opaque);
    if (!sprite) return std::nullopt;
    // Terrain drawn in front of the sprite hides it there.
    if (const auto ground = terrain_.pick(pixel + cameraView_.origin, *atlas_);
        ground && ground->nearness > sprite->nearness) {
        return std::nullopt;
    }
    const auto e = static_cast<entt::entity>(sprite->entity);
    if (!scene_->registry().valid(e)) return std::nullopt;
    return e;
}

void Engine::applyEditorRequests(EditorRequests r) {
    auto& reg = scene_->registry();
    const auto entityOf = [&](std::uint32_t id) {
        const auto e = static_cast<entt::entity>(id);
        return id != 0xffffffffu && reg.valid(e) ? e : entt::null;
    };
    if (const entt::entity e = entityOf(r.select); e != entt::null) selected_ = e;
    for (const EditorRequests::Edit& edit : r.edits) {
        if (selected_ == entt::null) break;
        if (!scene::setField(reg, selected_, edit.component, edit.field, edit.value,
                             {.assets = assets_.get(), .keep = nullptr})) {
            editorMessage_ =
                std::format("{}.{}: the value does not fit", edit.component, edit.field);
        }
    }
    if (const entt::entity e = entityOf(r.destroy); e != entt::null) {
        scene_->destroyLater(e);
        if (e == selected_) selected_ = entt::null;
        editorMessage_ = std::format("deleted #{}", static_cast<std::uint32_t>(entt::to_entity(e)));
    }
    std::string error;
    if (r.spawn) {
        // At the view's centre on the ground plane z = 0 (the inverse of project at z = 0).
        const glm::vec2 c = camera_.position;
        const entt::entity e =
            spawnPrefab(spawnPath_, {c.y + c.x * 0.5f, c.y - c.x * 0.5f, 0.0f}, &error);
        if (e != entt::null) {
            selected_ = e;
            editorMessage_ = "spawned " + scene::entityLabel(reg, e);
        } else {
            editorMessage_ = error;
        }
    }
    if (r.savePrefab && selected_ != entt::null) {
        editorMessage_ =
            savePrefab(selected_, savePrefabPath_, &error) ? "saved " + savePrefabPath_ : error;
    }
    if (r.saveEnvironment) {
        editorMessage_ = saveEnvironment({}, &error) ? "saved " + environmentPath_ : error;
    }
}

void Engine::muteLight(entt::entity light) {
    if (auto* l = scene_->registry().try_get<scene::Light>(light)) l->enabled = !l->enabled;
}

void Engine::soloLight(entt::entity light) {
    auto& reg = scene_->registry();
    // Undo the current solo first: every light gets its flag back.
    for (const auto& [e, enabled] : soloSaved_) {
        if (auto* l = reg.try_get<scene::Light>(e)) l->enabled = enabled;
    }
    soloSaved_.clear();
    if (light == soloLight_ || !reg.all_of<scene::Light>(light)) {
        soloLight_ = entt::null;
        return;
    }
    soloLight_ = light;
    for (auto [e, l] : reg.view<scene::Light>().each()) {
        soloSaved_.emplace_back(e, l.enabled);
        l.enabled = e == light;
    }
}

} // namespace obskur

namespace obskur {

void Engine::syncSpriteLayers() {
    // Sprite layers (M12.5) name their sheets by path; the engine loads each once and keeps it.
    for (const auto [e, layers] : scene_->registry().view<scene::SpriteLayers>().each()) {
        for (scene::SpriteLayer& l : layers.layers) {
            if (l.path.empty()) continue;
            auto it = layerAssets_.find(l.path);
            if (it == layerAssets_.end()) {
                assets::AnyHandle handle =
                    l.path.ends_with(".json")
                        ? assets::AnyHandle(assets_->load<anim::SpriteSheet>(l.path))
                        : assets::AnyHandle(assets_->load<assets::Image>(l.path));
                it = layerAssets_.emplace(l.path, std::move(handle)).first;
            }
            l.image = it->second.id();
        }
    }
}

void Engine::setScriptLine(entt::entity speaker, std::string_view text) {
    scriptLine_ = std::string(text);
    scriptSpeaker_ = text.empty() ? entt::null : speaker;
}

void Engine::drawScriptLine() {
    // A box along the bottom of the view: "Name: text" (the speaker's Name when it has one).
    const std::string localeFont = strings_.info(strings_.locale()).font;
    const ui::FontFace font = localeFont.empty() ? defaultUiFont() : uiFont(localeFont);
    std::string line = localise(scriptLine_);
    if (scene_->registry().valid(scriptSpeaker_)) {
        if (const auto* name = scene_->registry().try_get<scene::Name>(scriptSpeaker_)) {
            line = name->name + ": " + line;
        }
    }
    const glm::ivec2 view = layout_.targetSize;
    const ui::Rect box{.pos = {4, view.y - 18}, .size = {view.x - 8, 14}};
    uiOverlay_.rect(box, ui::Colour{12, 10, 20, 220});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(
        font, ui::Rect{.pos = box.pos + glm::ivec2{4, 0}, .size = box.size - glm::ivec2{8, 0}},
        ui::Anchor::Left, line);
}

void Engine::drawDamageNumbers() {
    // Damage numbers (M12.7): centred over their entity, fading over the last third of their life.
    const auto& reg = scene_->registry();
    auto view = reg.view<rpg::DamageNumber, scene::Transform>();
    if (view.begin() == view.end()) return;
    const ui::FontFace font = defaultUiFont();
    const glm::vec2 shift = glm::vec2(cameraView_.origin + cameraView_.margin);
    for (const auto [e, n, t] : view.each()) {
        const glm::vec2 s = project(glm::vec3{t.x, t.y, t.z}) - shift;
        const glm::ivec2 size =
            font ? ui::measureText(*font.font, n.text) : glm::ivec2{int(n.text.size()) * 6, 8};
        const glm::ivec2 pos{static_cast<int>(std::lround(s.x)) - size.x / 2,
                             static_cast<int>(std::lround(s.y)) - size.y};
        const float left = n.life > 0.0f ? 1.0f - n.age / n.life : 0.0f;
        const float alpha = std::clamp(left * 3.0f, 0.0f, 1.0f);
        ui::Colour colour = n.colour;
        colour.a = static_cast<std::uint8_t>(std::lround(float(colour.a) * alpha));
        ui::Colour shadow{0, 0, 0, colour.a};
        uiOverlay_.text(font, pos + glm::ivec2{1, 1}, n.text, shadow);
        uiOverlay_.text(font, pos, n.text, colour);
    }
}

void Engine::drawInteractPrompt() {
    // The HUD prompt (M12.3): "E  Open" in a small box above the bottom edge, for the first
    // player controller (in entity order) whose focus is an interactable.
    const auto& reg = scene_->registry();
    const rpg::Interactable* target = nullptr;
    for (const auto [e, c] : reg.view<rpg::PlayerController>().each()) {
        if (c.focus == entt::null || !reg.valid(c.focus)) continue;
        target = reg.try_get<rpg::Interactable>(c.focus);
        if (target != nullptr) break;
    }
    if (target == nullptr || target->prompt.empty()) return;
    std::string key;
    for (const input::ActionBinding& a : scene_->input().bindings().actions) {
        if (a.name != "interact" || a.sources.empty()) continue;
        key = input::sourceName(a.sources.front());
        if (const std::size_t colon = key.find(':'); colon != std::string::npos) {
            key = key.substr(colon + 1);
        }
        break;
    }
    const std::string localeFont = strings_.info(strings_.locale()).font;
    const ui::FontFace font = localeFont.empty() ? defaultUiFont() : uiFont(localeFont);
    const std::string text =
        key.empty() ? localise(target->prompt) : key + "  " + localise(target->prompt);
    const glm::ivec2 view = layout_.targetSize;
    const int textWidth =
        font ? ui::measureText(*font.font, text).x : static_cast<int>(text.size()) * 6;
    const int width = std::min(view.x - 8, textWidth + 10);
    const ui::Rect box{.pos = {(view.x - width) / 2, view.y - 16}, .size = {width, 12}};
    uiOverlay_.rect(box, ui::Colour{12, 10, 20, 200});
    uiOverlay_.frame(box, ui::Colour{200, 190, 160, 255});
    uiOverlay_.text(font, box, ui::Anchor::Centre, text);
}

} // namespace obskur
