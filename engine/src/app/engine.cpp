#include "app/engine.hpp"
#include "app/attack_warning.hpp"
#include "core/profile.hpp"

#include "core/hash.hpp"
#include "core/log.hpp"
#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/profile.hpp"
#include "gfx/state.hpp"
#include "render/atlas.hpp"
#include "render/extract.hpp"
#include "render/output.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/records.hpp"

#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#ifdef OBSKUR_TRACY
#include "app/profile_wait.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
#ifdef OBSKUR_TRACY
    if (!waitForProfiler()) return nullptr;
#endif
    OBSKUR_ZONE("Create engine");
    if (desc.startupFailed) return nullptr;
    if (desc.render.artPixelsPerUnit < 1 || desc.render.artPixelsPerUnit > 4 ||
        desc.render.worldViewWidth < 0 ||
        desc.render.worldViewWidth > render::kMaxTargetSize / desc.render.artPixelsPerUnit) {
        log::error("Invalid world view width or art density");
        return nullptr;
    }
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
    rpg::registerPartyTypes();
    rpg::registerNpcTypes();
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
    engine->output_->ensureTarget(engine->worldLayout_.targetSize);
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
            const int limit = self->atlas_->pageSize() - 2 * render::kAtlasPadding;
            if (sheet.albedo.width <= limit && sheet.albedo.height <= limit) {
                self->atlas_->forgetSheet(id);
                self->uploadSpriteImage(id, sheet.albedo, sheet.material(), sheet.emissiveMap());
                return;
            }
            std::string sheetError;
            if (!self->atlas_->splitSheet(id, sheet, sheetError)) {
                log::error("assets: {}: {}", self->assets_->path(id), sheetError);
            } else if (id < self->spriteImages_.size()) {
                self->atlas_->release(self->spriteImages_[id]);
            }
        });
    // The last asset handle owns the lifetime of the sprite or split frames.
    const auto emptySlot = [self](assets::AssetId id) {
        self->atlas_->forgetSheet(id);
        if (id < self->spriteImages_.size()) self->atlas_->release(self->spriteImages_[id]);
    };
    // A reloaded map is applied again in place (hot reload, §13.1).
    engine->assets_->onReady<world::TiledMap>([self](assets::AssetId id, const world::TiledMap&) {
        self->checkPreparedReload(id);
        if (self->mapAsset_.valid() && id == self->mapAsset_.id() && self->mapAsset_.ready()) {
            self->applyMap(true);
        }
    });
    engine->assets_->onReady<scene::Prefab>(
        [self](assets::AssetId id, const scene::Prefab&) { self->checkPreparedReload(id); });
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
    engine->updateLayouts(engine->window_->pixelSize());
    engine->applyLocale();
#if OBSKUR_SCRIPTING
    engine->scripts_ = std::make_unique<script::ScriptHost>(engine->assets_->vfs());
    engine->scripts_->setServices(
        {.assets = engine->assets_.get(),
         .playSound =
             [self](std::string_view path) { self->playSound(path, scene::AudioBus::Sfx); },
         .changeScene = [self](std::string_view map,
                               std::string_view spawn) { self->travel(map, spawn); },
         .world = &engine->world_,
         .say = [self](entt::entity speaker,
                       std::string_view text) { self->setScriptLine(speaker, text); },
         .setLocale = [self](std::string_view locale) { return self->setLocale(locale); },
         .spawnPoint = [self](std::string_view name) { return self->spawnPoint(name); },
         .quests = engine->quests_.get(),
         .cue = [self](auto op, auto actor, auto arg, float x, float y,
                       float z) { return self->cutscene().command(op, actor, arg, x, y, z); }});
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
          render::computeOutputLayout(desc.render.resolution, window_->pixelSize(), scaleMode_)),
      worldLayout_(render::worldLayout(layout_, desc.render.resolution, desc.render.worldViewWidth,
                                       desc.render.artPixelsPerUnit)) {
    camera_.mode = options.cameraMode.value_or(desc.render.cameraMode);
    scene_ = std::make_unique<scene::Scene>();
    attachCombatFeedback();
#if OBSKUR_EDITOR
    scene_->events().sink<rpg::Damaged>().connect<&Playtest::onDamage>(playtest_);
#endif
    dialogue_ = std::make_unique<DialogueDirector>(*this);
    quests_ = std::make_unique<rpg::QuestTracker>(records_, world_);
    quests_->attach(*scene_);
}

Engine::~Engine() {
    gfx::closeProfileContext();
    if (settings_.vibration) rumble_.stop();
    if (data::activeStrings() == &strings_) data::setActiveStrings(nullptr);
    // The hook and the start callback go first: what they captured (a game's systems) may
    // still use the scene.
    flow_.reset();
    fixedUpdateHook_ = nullptr;
    desc_.start = nullptr;
    // Then scripts end (their on_destroy may still read the scene).
    detachScripts();
    scripts_.reset();
    dialogue_.reset(); // these listen to the scene's events
    quests_.reset();
    projectCombat_.reset(); // disconnect before the scene dispatcher is destroyed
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
    if (!placed) {
        atlas_->release(slot);
        placed = atlas_->add(image);
    }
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
    OBSKUR_ZONE("Engine tick");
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
    updatePreparedTravel();
    const TickResult r = loop_.tick([this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(r.alpha, r.steps);
}

bool Engine::step(int n) {
    OBSKUR_ZONE("Manual steps");
    assets_->update();
    updatePreparedTravel();
    loop_.step(n, [this](double dt) { fixedUpdate(dt); });
    return renderAndPresent(1.0, n);
}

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
    OBSKUR_ZONE("Fixed update");
#if OBSKUR_EDITOR
    if (overlay_ && overlay_->previewRunning()) {
        devices_.clearEdges();
        return;
    }
#endif
    // Input edges are latched per step (§7.1), then the phases and events run (§7.3, §7.4).
    input::Input& in = scene_->input();
    bool pointerPressed = false, pointerHeld = false;
    if (replay_ && replayNext_ < replay_->size()) {
        in.replay(replay_->actionNames(), replay_->axisNames(), replay_->frame(replayNext_++));
        devices_.clearEdges();
    } else {
        replay_.reset(); // played out: the devices take over
        // Capture the ray through the displayed frame. Playback may have a different
        // viewport, presentation rate or shake setting. Hidden players accept injected input.
        std::optional<glm::vec2> ground;
        if (devices_.lastPressed()) {
            std::optional<glm::vec2> mouse;
            if (!options_.hidden)
                mouse = window_->mousePixel();
            else if (devices_.hasMouse())
                mouse = devices_.mouse();
            if (mouse) {
                if (auto point = render::windowToWorld(worldLayout_, cameraView_, *mouse + .5f, 0))
                    ground = glm::vec2(*point);
            }
        }
        // An action can share a gamepad button with Cancel. Only a physical
        // pointer may start a drag or activate a widget under the cursor.
        if (!uiStack_.empty()) {
            input::Source pointer{input::Device::Mouse, 1};
            for (const auto& action : bindings_.actions) {
                if (action.name != uiActions_.click) continue;
                for (auto source : action.sources) {
                    if (source.device == input::Device::Mouse) {
                        pointer = source;
                        break;
                    }
                }
            }
            pointerPressed = devices_.presses(pointer) != 0;
            pointerHeld = devices_.down(pointer);
        }
        in.latch(devices_, ground);
    }
    if (recording_)
        recording_->append(in.capture(recording_->actionNames(), recording_->axisNames()));

    // A queued transfer supersedes no transition. Starting a transition cancels the request.
    activatePreparedTravel();

    // A pending transition midpoint runs before anything else in the step (M9.6).
    if (transition_.midpointPending) {
        transition_.midpointPending = false;
        transition_.midpointDone = true;
        auto midpoint = std::move(transition_.midpoint);
        if (midpoint) midpoint(*this);
    }

    // Menus take this step's input; the world then sees none (M9.6).
    const float fdt = static_cast<float>(dt);
    cutscene_.input(in.down(uiActions_.confirm), in.pressed(uiActions_.cancel), float(dt));
    if (!uiStack_.empty()) {
        if (const ui::Theme* theme = uiTheme()) {
            ui::UiInput uin = ui::uiInputFrom(scene_->input(), navRepeat_, fdt, uiActions_);
            if (!options_.hidden) {
                if (auto mouse = window_->mousePixel()) uin.mouse = windowToUi(*mouse);
            } else if (devices_.hasMouse() && !replay_) {
                uin.mouse = windowToUi(in.mouse());
            }
            uin.click = pointerPressed;
            uin.pointerHeld = pointerHeld;
            uiStack_.update(uin, *theme, uiSafe_);
            playUiSounds(uiStack_.sounds());
        }
        scene_->input().reset();
    }
    if (cutscene_.active()) {
        in.reset();
        cutscene_.stepTimeline();
    }
    dialogue_->update(fdt);
    uiTweens_.step(scene_->registry(), fdt);
    stepTransition(fdt);

    if (!uiStack_.worldPaused()) {
        scene_->setViewCentre(camera_.position); // used while the scene's camera follows nothing
        scene_->step(fdt);
        playCombatFeedback();
        world_.advance(static_cast<double>(fdt)); // the world clock (§15.1)
        stepTravel(); // the hour, warps and fast-travel discovery (§15.10)
    }
    if (flow_) flow_->update();
    if (fixedUpdateHook_) fixedUpdateHook_(dt);
#if OBSKUR_EDITOR
    captureStep();
#endif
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

void Engine::updateLayouts(glm::ivec2 size) {
    layout_ = render::computeOutputLayout(desc_.render.resolution, size, scaleMode_);
    worldLayout_ = render::worldLayout(layout_, desc_.render.resolution,
                                       desc_.render.worldViewWidth, desc_.render.artPixelsPerUnit);
    const auto viewport =
        render::uiViewport(layout_, size, settings_.uiScale, settings_.uiSafeInset);
    uiLayout_ = viewport.layout;
    const ui::Rect safe{viewport.safe.pos, viewport.safe.size};
    if (uiSafe_ == safe) return;
    uiSafe_ = safe;
    if (!uiStack_.empty()) {
        dialogue_->reflow(safe.size.x);
        if (const auto* theme = uiTheme()) uiStack_.reflow(*theme, safe);
    }
}

std::optional<glm::ivec2> Engine::windowToUi(glm::vec2 pixel) const {
    const auto p = render::windowToFramebuffer(uiLayout_, {}, pixel + .5f);
    if (!p || !uiSafe_.contains(*p)) return std::nullopt;
    return p;
}

std::optional<glm::ivec2> Engine::cursorTargetPixel() const {
    const std::optional<glm::vec2> mouse = window_->mousePixel();
    if (!mouse) return std::nullopt;
    return render::windowToFramebuffer(worldLayout_, cameraView_, *mouse + 0.5f);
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
                         .flashIntensity = settings_.flashIntensity,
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
                              scene::keyLightDirection(env), env.lit && env.terrainShadows,
                              quality().softShadows);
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
            const float density = float(worldLayout_.artPixelsPerUnit);
            const float cloudPeriod = 256.0f * std::max(env.cloudScale, 1.0f);
            gbuffer_->light({.sky = scene::skyLight(env),
                             .ground = scene::groundLight(env),
                             .sunDirection = scene::keyLightDirection(env),
                             .sun = scene::keyLight(env),
                             .wrap = env.sunWrap,
                             .clouds = {.cover = std::clamp(env.cloudCover, 0.0f, 1.0f),
                                        .strength = std::clamp(env.cloudStrength, 0.0f, 1.0f),
                                        .height = env.cloudHeight * density,
                                        .scale = env.cloudScale * density,
                                        .softness = env.cloudSoftness,
                                        .offset = scene::windOffset(env, atmosphereSeconds(),
                                                                    env.cloudSpeed, cloudPeriod) *
                                                  density},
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
                 .flashIntensity = settings_.flashIntensity,
                 .wind = nullptr,
                 .palette = &framePalette_},
                frameTranslucentLight(),
                {.albedo = &gbuffer_->albedo(),
                 .depthTexture = &output_->depthTexture(),
                 .strength = std::clamp(env.reflectStrength, 0.0f, 1.0f),
                 .fade = std::clamp(env.reflectFade, 0.0f, 1.0f),
                 .depth = std::max(env.reflectDepth, 0.0f) * float(worldLayout_.artPixelsPerUnit),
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
                                       .flashIntensity = settings_.flashIntensity,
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
            if (!quality().fog || env.fogDensity <= 0.0f) return;
            const float density = float(worldLayout_.artPixelsPerUnit);
            const float period = 256.0f * std::max(env.fogNoiseScale, 1.0f);
            gbuffer_->fog(
                {.cap = env.fogCap,
                 .color = scene::fogLight(env),
                 .height = env.fogHeight * density,
                 .density = env.fogDensity / density,
                 .max = env.fogMax,
                 .noise = env.fogNoise,
                 .scale = env.fogNoiseScale * density,
                 .offset = scene::windOffset(env, atmosphereSeconds(), 1.0f, period) * density,
                 .bands = env.fogBands},
                frameLightView());
        }));
    // Pass 8, bloom (§9.5, M7.6): emissive halos, banded, added into C.
    pipeline_.add(std::make_unique<FunctionPass>(
        "bloom", std::vector<std::string>{"C", "E"}, std::vector<std::string>{"C"}, [this] {
            const scene::Environment& env = scene_->zonedEnvironment();
            if (!env.lit || !quality().bloom) return;
            gbuffer_->bloom({.cap = env.bloomCap,
                             .spread = env.bloomSpread,
                             .intensity = env.bloomIntensity,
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

void Engine::resolve() {
    const scene::Environment& env = scene_->zonedEnvironment();
    render::ResolveView view{.origin = frameOrigin_};
    if (debugView_ == render::DebugView::Final) {
        view.exposure = env.exposure;
        view.gradeStrength = env.gradeStrength;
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
        gfx::Texture3D::create(
            {.size = glm::ivec3(lut->size), .label = name, .group = gfx::TextureGroup::Palette},
            lut->texels.data()));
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

void Engine::drawSprites(const render::QuadView& view, float alpha) {
    OBSKUR_ZONE("Extract and draw sprites");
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
    const render::ExtractStats extracted =
        render::extract(*scene_,
                        {.origin = view.origin,
                         .target = view.target,
                         .alpha = alpha,
                         .images = spriteImages_,
                         .texture = 0,
                         .pixel = particlePixel_,
                         .seconds = atmosphereSeconds(),
                         .picks = &picks_,
                         .artPixelsPerUnit = float(worldLayout_.artPixelsPerUnit),
                         .sheets = &atlas_->sheets()},
                        frameArena_, renderList_);
    OBSKUR_PLOT("Frame arena bytes used", static_cast<std::int64_t>(frameArena_.used()));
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
    OBSKUR_ZONE("Render and present");
    gfx::beginProfileFrame();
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
    updateLayouts(size);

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
            render::cameraTopLeft(
                (camera_.position +
                 (settings_.reducedMotion ? glm::vec2{} : scene_->camera().shakeOffset())) *
                    float(worldLayout_.artPixelsPerUnit),
                worldLayout_.targetSize),
            worldLayout_.targetSize, camera_.mode);
        const glm::ivec2 target = cameraView_.framebufferSize;
        const glm::ivec2 origin = cameraView_.origin;
        output_->ensureTarget(target);
        gbuffer_->ensure(target, output_->depthTexture());
        depthRange_ =
            obskur::depthRange(float(origin.y), target.y,
                               desc_.render.heightRange.x * float(worldLayout_.artPixelsPerUnit),
                               desc_.render.heightRange.y * float(worldLayout_.artPixelsPerUnit));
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
        // GPU time per pass (§9.12): one slot per pipeline pass, then UI and output.
        if (passTimers_.slots() != pipeline_.passes().size() + 2) {
            passTimers_ = gfx::GpuTimers(pipeline_.passes().size() + 2);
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
            OBSKUR_ZONE("Read back world");
            lastTarget_ = output_->readTarget();
            lastTargetDepth_ = output_->readTargetDepth();
        }
    }

    // Pass 12 (§9.5), drawn first: the game UI into its independently sized target.
    uiOverlay_.clear();
    drawAttackWarnings(uiOverlay_, scene_->registry(), worldLayout_, cameraView_, uiLayout_);
    drawDamageNumbers();
    drawBarks();
    lastHud_ = {};
    if (hud_.enabled && uiStack_.empty()) drawGameHud();
    lastMinimap_ = {};
    if (minimap_.enabled && uiStack_.empty()) drawMinimapOverlay();
    if (!scriptLine_.empty()) {
        drawScriptLine();
    } else if (uiStack_.empty()) {
        drawInteractPrompt();
    }
    if (!uiStack_.empty()) {
        if (const ui::Theme* theme = uiTheme())
            uiStack_.draw(uiOverlay_, *theme, ui::Rect{.size = uiLayout_.targetSize});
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
    cutscene_.draw(uiOverlay_, uiLayout_.targetSize);
    passTimers_.begin(pipeline_.passes().size());
    gfx::profilePass(
        "UI", [&] { uiRenderer_->render(ui_, uiLayout_.targetSize, transitionDraw, &uiOverlay_); });
    passTimers_.end();
    if (options_.captureFrames) {
        OBSKUR_ZONE("Read back UI");
        lastUi_ = uiRenderer_->readTarget();
    }

    // Pass 11 (§9.5): the target into the window; then pass 12 lays the UI over it without the
    // camera's sub-pixel shift, so it stays locked to the screen.
    passTimers_.begin(pipeline_.passes().size() + 1);
    gfx::profilePass("Output", [&] {
        output_->upscale(worldLayout_, size, cameraView_);
        if (uiRenderer_->lastDraws() > 0)
            output_->overlay(uiLayout_, size, uiRenderer_->target(), layout_.dest);
    });

    passTimers_.end();

    // Pass 13 (§9.5): the editor draws at native resolution over the finished frame.
#if OBSKUR_EDITOR
    if (overlayVisible()) gfx::profilePass("Editor", [&] { renderOverlay(alpha); });
#endif

    gfx::bindDefaultFramebuffer(); // read back the window
    if (options_.captureFrames
#if OBSKUR_EDITOR
        || playtest_.report
#endif
    ) {
        OBSKUR_ZONE("Read back window");
        lastFrame_ = gfx::readImage(size);
        for (std::size_t i = 3; i < lastFrame_.pixels.size(); i += 4) lastFrame_.pixels[i] = 255;
    }

    if (options_.verifyClear && frames_ == 0 && !verifyClear(*window_, desc_.clearColor)) {
        return false;
    }

#if OBSKUR_EDITOR
    if (playtest_.report) {
        playtest_.report = false;
        if (prefPath_.empty() || !writeReport(prefPath_ + "playtest"))
            log::error("Unable to write playtest report");
    }
#endif
    {
        OBSKUR_ZONE("Swap buffers");
        window_->swap();
    }
    gfx::collectProfileFrame();
    OBSKUR_FRAME();
    ++frames_;
    return true;
}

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

} // namespace obskur
