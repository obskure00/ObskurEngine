// The engine's editor overlay (ImGui, F1) and editor requests: picking, muting and soloing
// lights. Split from engine.cpp.

#include "app/engine.hpp"

#include "gfx/debug.hpp"
#include "gfx/state.hpp"
#include "platform/input_events.hpp"
#include "render/atlas.hpp"
#include "render/output.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#if OBSKUR_EDITOR
#include "app/world_view.hpp"
#include "editor/animation_timeline.hpp"
#include "editor/debug_overlay.hpp"
#include "sim/anim/graph.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace obskur {

#if OBSKUR_EDITOR
bool Engine::handleEvent(const SDL_Event& event) {
    rumble_.observe(event);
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
    const auto density = float(worldLayout_.artPixelsPerUnit);
    render::viewWorldBounds(cameraView_.origin, cameraView_.framebufferSize, zRange * density, lo,
                            hi);
    lo /= density;
    hi /= density;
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
        const auto toWindow = [&](glm::vec3 w) {
            return render::worldToWindow(worldLayout_, cameraView_, w);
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
        const auto toWindow = [&](glm::vec3 w) {
            return render::worldToWindow(worldLayout_, cameraView_, w);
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
    const anim::Animator* animator = nullptr;
    const anim::SpriteSheet* sheet = nullptr;
    const anim::GraphPlayer* graph = nullptr;
    std::optional<editor::OutfitView> outfit;
    if ((inspectorPanel_ || databasePanel_) && selected_ != entt::null) {
        animator = scene_->registry().try_get<anim::Animator>(selected_);
        if (animator && assets_->state(animator->sheet) == assets::AssetState::Ready) {
            sheet = &assets_->get<anim::SpriteSheet>(animator->sheet);
            graph = scene_->registry().try_get<anim::GraphPlayer>(selected_);
            if (const auto* sprite = scene_->registry().try_get<scene::Sprite>(selected_)) {
                if (const auto* layers = scene_->registry().try_get<scene::SpriteLayers>(selected_))
                    outfit.emplace(
                        editor::OutfitView{*assets_, *sprite, *layers, scene_->palette()});
            }
        }
        if (inspectorPanel_)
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
    std::string loadEnvironmentRequest;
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
                .presets = [this] { return assets_->vfs().list("environments", ".json"); },
                .load = &loadEnvironmentRequest,
                .message = editorMessage_,
            },
        .viewport =
            {
                .open = &viewportPanel_,
                .texture = output_->targetTexture().id(),
                .textureSize = output_->targetSize(),
                .viewPos = glm::ivec2(cameraView_.margin),
                .viewSize = worldLayout_.targetSize,
                .clicked = &clicked,
                .selection = selection,
                .selectionText = selectionText,
            },
        .world = editor::worldView(*this, mapDesc_.prefabFolder),
        .hudTheme = overlay_->hudEditorOpen() ? uiTheme() : nullptr,
        .uiRenderer = uiRenderer_.get(),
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
                .animator = animator,
                .sheet = sheet,
                .graph = graph,
                .outfit = outfit ? &*outfit : nullptr,
                .prefs = prefPath_,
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
        .rpgTools = [this] { playtest_.draw(*this); },
        .playTimeline = [this](std::string_view id) -> std::string {
            if (cutscene_.playTimeline(id)) return {};
            return cutscene_.timelineError();
        },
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
    if (!loadEnvironmentRequest.empty() && !saveEnvironmentRequest) {
        std::string why;
        editorMessage_ = loadEnvironment(loadEnvironmentRequest, &why)
                             ? "loaded " + loadEnvironmentRequest
                             : why;
    }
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
    rumble_.observe(event);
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
std::optional<entt::entity> Engine::pickEntity(glm::ivec2 pixel, int floor) const {
    if (floor < -1 || floor >= scene_->map().floorCount()) return std::nullopt;
    const auto accept = [&](std::uint32_t id) {
        if (floor == -1) return true;
        const auto e = static_cast<entt::entity>(id);
        const auto& reg = scene_->registry();
        if (!reg.valid(e)) return false;
        const auto* t = reg.try_get<scene::Transform>(e);
        return t && world::supportFloor(scene_->map(), {t->x, t->y, t->z}) == floor;
    };
    const render::TexelOpaque opaque = [this](int page, glm::ivec2 texel) {
        return atlas_->opaqueAt(page, texel);
    };
    const auto sprite = render::pickSprite(picks_, pixel, cameraView_.origin, opaque, accept);
    if (!sprite) return std::nullopt;
    // Terrain drawn in front of the sprite hides it there.
    if (const auto ground = terrain_.pick(pixel + cameraView_.origin, *atlas_, floor);
        ground && ground->nearness > sprite->nearness) {
        return std::nullopt;
    }
    const auto e = static_cast<entt::entity>(sprite->entity);
    if (!scene_->registry().valid(e)) return std::nullopt;
    return e;
}

std::optional<rpg::NavCell> Engine::pickDestination(glm::ivec2 pixel, int floor,
                                                    const rpg::NavGrid& grid) const {
    if (floor < 0 || floor >= scene_->map().floorCount()) return std::nullopt;
    const auto pick = terrain_.pick(pixel + cameraView_.origin, *atlas_, floor);
    if (!pick || (pick->quad.surface != world::TerrainSurface::Top &&
                  pick->quad.surface != world::TerrainSurface::Slope))
        return std::nullopt;
    const rpg::NavCell node{pick->quad.cell, floor};
    if (!grid.walkable(node)) return std::nullopt;
    return node;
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
