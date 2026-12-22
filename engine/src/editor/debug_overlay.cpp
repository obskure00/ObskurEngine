#include "editor/debug_overlay.hpp"
#include "editor/animation_timeline.hpp"
#include "editor/hud_panel.hpp"
#include "editor/preview.hpp"
#include "editor/timeline_panel.hpp"

#include "core/log.hpp"
#include "core/profile.hpp"
#include "gfx/texture_memory.hpp"
#include "platform/window.hpp"
#include "render/gbuffer.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h> // DockBuilder: the default layout
#include <imgui_stdlib.h>   // InputText on std::string

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <string>

namespace obskur::editor {
namespace {

// GLSL version for ImGui's shaders: the engine's GL 3.3 core profile (D3).
constexpr const char* kGlslVersion = "#version 330 core";

constexpr float kGraphWidth = 240.0f;
constexpr float kGraphHeight = 48.0f;

float frameMsAt(void* data, int i) {
    const auto& stats = *static_cast<const FrameStats*>(data);
    return static_cast<float>(stats.frameSeconds(static_cast<std::size_t>(i)) * 1000.0);
}

float stepsAt(void* data, int i) {
    const auto& stats = *static_cast<const FrameStats*>(data);
    return static_cast<float>(stats.steps(static_cast<std::size_t>(i)));
}

// Restores the previous ImGui context on scope exit, so several overlays (for example several
// engines in one test process) never draw into each other's context.
class ContextScope {
public:
    explicit ContextScope(ImGuiContext* context) : previous_(ImGui::GetCurrentContext()) {
        ImGui::SetCurrentContext(context);
    }
    ~ContextScope() { ImGui::SetCurrentContext(previous_); }

    ContextScope(const ContextScope&) = delete;
    ContextScope& operator=(const ContextScope&) = delete;

private:
    ImGuiContext* previous_;
};

// The small window at the top left: the frame rate, the panel switches and the game's note.
void drawStats(const OverlayFrame& frame, ImVec2 corner, bool& showRpg, bool& showWorld,
               bool& showHud, bool& showTimeline) {
    constexpr float kPad = 10.0f;
    ImGui::SetNextWindowPos({corner.x + kPad, corner.y + kPad});
    ImGui::SetNextWindowBgAlpha(0.75f);
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking;

    if (ImGui::Begin("Frame stats", nullptr, kFlags)) {
        const FrameStats& stats = *frame.stats;
        ImGui::Text("%.1f FPS  (%.2f ms)", stats.fps(), stats.lastFrameSeconds() * 1000.0);
        // Frame-time graph, scaled to at least the 30 Hz frame time so a steady 60 Hz line
        // sits in the lower half and spikes stand out.
        const int count = static_cast<int>(stats.size());
        const float maxMs = static_cast<float>(stats.maxFrameSeconds() * 1000.0);
        const float graphMaxMs = std::max(1000.0f / 30.0f, maxMs * 1.1f);
        char label[64];
        SDL_snprintf(label, sizeof(label), "avg %.2f  max %.2f ms",
                     stats.averageFrameSeconds() * 1000.0, static_cast<double>(maxMs));
        ImGui::PlotLines("##frame_ms", &frameMsAt, const_cast<FrameStats*>(&stats), count, 0, label,
                         0.0f, graphMaxMs, {kGraphWidth, kGraphHeight});
        ImGui::Separator();
        // The panels (§17): each opens a dockable window.
        const auto toggle = [](const char* name, bool* open) {
            if (open != nullptr) ImGui::Checkbox(name, open);
        };
        toggle("Viewport", frame.viewport.open);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("Console", frame.console.open);
        toggle("Entities", frame.entities.open);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("Inspector", frame.inspector.open);
        if (frame.environment.environment != nullptr) toggle("Environment", frame.environment.open);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("Lights", frame.panels.lights);
        toggle("Render", frame.panels.render);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("Physics", frame.panels.physics);
        toggle("Assets", frame.panels.assets);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("Profiler", frame.panels.profiler);
        toggle("Database", frame.panels.database);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("RPG", &showRpg);
        toggle("World", &showWorld);
        ImGui::SameLine(kGraphWidth * 0.5f);
        toggle("HUD layout", &showHud);
        toggle("Timeline", &showTimeline);
        if (!frame.note.empty()) {
            ImGui::Separator();
            ImGui::TextUnformatted(frame.note.data(), frame.note.data() + frame.note.size());
        }
        ImGui::TextDisabled("F1 hides the editor");
    }
    ImGui::End();
}

bool beginPanel(const char* name, bool* open, ImVec2 size) {
    if (open == nullptr || !*open) return false;
    ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
    if (ImGui::Begin(name, open)) return true;
    ImGui::End();
    return false;
}

// The Profiler panel (§17, M10.3): frame times, fixed steps per frame and the phase timings.
void drawProfiler(const OverlayFrame& frame) {
    if (!beginPanel("Profiler", frame.panels.profiler, {320.0f, 360.0f})) return;
#ifdef OBSKUR_TRACY
    ImGui::TextUnformatted(TracyIsConnected ? "Tracy connected (local)" : "Tracy disconnected");
#endif
    const FrameStats& stats = *frame.stats;
    const int count = static_cast<int>(stats.size());
    ImGui::Text("Fixed steps this frame: %d", stats.lastSteps());
    const float graphMaxSteps = static_cast<float>(std::max(stats.maxSteps(), 2));
    ImGui::PlotHistogram("##steps", &stepsAt, const_cast<FrameStats*>(&stats), count, 0, nullptr,
                         0.0f, graphMaxSteps, {kGraphWidth, kGraphHeight * 0.5f});
    ImGui::Text("Total steps %llu  dt %.2f ms", static_cast<unsigned long long>(frame.totalSteps),
                frame.fixedDt * 1000.0);
    ImGui::Text("Time scale %.2f  alpha %.2f", frame.timeScale, frame.alpha);
    ImGui::Separator();
    ImGui::TextDisabled("Last fixed step, by phase and system");
    if (ImGui::BeginTable("##phases", 2,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame)) {
        for (const TimingRow& row : frame.timings) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (row.phase) {
                ImGui::TextUnformatted(row.name.c_str());
            } else {
                ImGui::TextDisabled("  %s", row.name.c_str());
            }
            ImGui::TableNextColumn();
            ImGui::Text("%.3f ms", row.milliseconds);
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void drawTextureMemory() {
    const auto& memory = gfx::textureMemory();
    if (!memory.enabled) return;
    constexpr double mib = 1024.0 * 1024.0;
    ImGui::Text("Texels %.2f MiB, peak %.2f MiB", static_cast<double>(memory.current) / mib,
                static_cast<double>(memory.peak) / mib);
    if (!ImGui::TreeNode("Texture allocations")) return;
    ImGui::TextDisabled("Requested storage, excludes driver overhead");
    if (ImGui::SmallButton("Reset peak")) gfx::resetTexturePeak();
    for (std::size_t i = 0; i < memory.byGroup.size(); ++i) {
        if (!memory.byGroup[i]) continue;
        if (!ImGui::TreeNode(gfx::kTextureGroups[i], "%s  %.2f MiB", gfx::kTextureGroups[i],
                             static_cast<double>(memory.byGroup[i]) / mib))
            continue;
        for (const auto& [id, tex] : memory.live) {
            if (static_cast<std::size_t>(tex.group) != i) continue;
            ImGui::Text("#%u %s  %dx%dx%d  %llu B", static_cast<unsigned>(id), tex.label.c_str(),
                        tex.extent.x, tex.extent.y, tex.extent.z,
                        static_cast<unsigned long long>(tex.bytes));
        }
        ImGui::TreePop();
    }
    ImGui::TreePop();
}

// The Render panel (§9.12, §17): GL objects, the output and camera, the atlas, the batcher, the
// passes with their GPU times and toggles, and the buffer view.
void drawRender(const OverlayFrame& frame) {
    if (!beginPanel("Render", frame.panels.render, {340.0f, 520.0f})) return;
    // gfx (M1.1): live GL objects, state cache effect, debug output.
    const GfxOverlayInfo& gfx = frame.gfx;
    ImGui::Separator();
    ImGui::Text("Buffers %zu  VAOs %zu  Textures %zu", gfx.buffers, gfx.vertexArrays, gfx.textures);
    ImGui::Text("FBOs %zu  Programs %zu", gfx.framebuffers, gfx.programs);
    ImGui::Text("GL state %llu set, %llu skipped", static_cast<unsigned long long>(gfx.stateIssued),
                static_cast<unsigned long long>(gfx.stateSkipped));
    if (gfx.debugOutput) {
        ImGui::Text("KHR_debug on, %llu errors", static_cast<unsigned long long>(gfx.glErrors));
    } else {
        ImGui::TextDisabled("KHR_debug off");
    }
    drawTextureMemory();
    // Output (M1.2): target size, scale and the scale mode selector.
    const OutputOverlayInfo& out = frame.output;
    const render::OutputLayout& layout = out.layout;
    ImGui::Separator();
    ImGui::Text("Target %dx%d (base %dx%d)", layout.targetSize.x, layout.targetSize.y, out.base.x,
                out.base.y);
    ImGui::Text("Window %dx%d px, scale %.3f x %.3f", out.window.x, out.window.y,
                static_cast<double>(layout.scale.x), static_cast<double>(layout.scale.y));
    ImGui::Text("Dest %d,%d %dx%d%s", layout.dest.pos.x, layout.dest.pos.y, layout.dest.size.x,
                layout.dest.size.y, layout.exact() ? "  (exact)" : "");
    if (out.scaleMode) {
        constexpr ScaleMode kModes[] = {ScaleMode::IntegerLetterbox, ScaleMode::IntegerExpand,
                                        ScaleMode::Fit};
        ImGui::SetNextItemWidth(kGraphWidth * 0.6f);
        const std::string current(render::scaleModeName(*out.scaleMode));
        if (ImGui::BeginCombo("Scale mode", current.c_str())) {
            for (ScaleMode mode : kModes) {
                const std::string name(render::scaleModeName(mode));
                if (ImGui::Selectable(name.c_str(), mode == *out.scaleMode)) {
                    *out.scaleMode = mode;
                }
            }
            ImGui::EndCombo();
        }
    }
    // Camera (M1.5): position, the snapped origin and the smooth fraction, and the mode.
    const CameraOverlayInfo& cam = frame.camera;
    ImGui::Separator();
    ImGui::Text("Camera %.2f, %.2f", static_cast<double>(cam.position.x),
                static_cast<double>(cam.position.y));
    ImGui::Text("Origin %d, %d frac %.2f, %.2f", cam.view.origin.x, cam.view.origin.y,
                static_cast<double>(cam.view.fraction.x), static_cast<double>(cam.view.fraction.y));
    if (cam.mode != nullptr) {
        constexpr CameraMode kCameraModes[] = {CameraMode::Pixel, CameraMode::Smooth};
        ImGui::SetNextItemWidth(kGraphWidth * 0.6f);
        const std::string current(render::cameraModeName(*cam.mode));
        if (ImGui::BeginCombo("Camera", current.c_str())) {
            for (CameraMode mode : kCameraModes) {
                const std::string name(render::cameraModeName(mode));
                if (ImGui::Selectable(name.c_str(), mode == *cam.mode)) *cam.mode = mode;
            }
            ImGui::EndCombo();
        }
    }
    // Atlas pages (M1.3): pages in use, packed images, fill and texture memory.
    const render::AtlasStats& atlas = frame.atlas;
    ImGui::Separator();
    if (atlas.pages > 0) {
        ImGui::Text("Atlas %d/%d pages of %d, %zu images", atlas.pages, atlas.layers,
                    atlas.pageSize, atlas.regions);
        ImGui::Text("Atlas fill %.1f%%, %.1f MiB", atlas.fill * 100.0,
                    static_cast<double>(atlas.bytes) / (1024.0 * 1024.0));
    } else {
        ImGui::TextDisabled("Atlas empty (pages of %d)", atlas.pageSize);
    }
    ImGui::Text("Rejected frames %zu, channel arrays %.1f MiB", atlas.rejectedFrames,
                static_cast<double>(atlas.channelBytes) / (1024.0 * 1024.0));
    if (!atlas.usage.empty() && ImGui::TreeNode("Atlas pages")) {
        for (std::size_t i = 0; i < atlas.usage.size(); ++i) {
            const auto& page = atlas.usage[i];
            ImGui::Text("%zu: %zu slots, %.1f%% used, %llu padding texels", i, page.regions,
                        100.0 * static_cast<double>(page.reserved) /
                            (double(atlas.pageSize) * atlas.pageSize),
                        static_cast<unsigned long long>(page.padding));
        }
        ImGui::TreePop();
    }
    // Quad batcher (M1.4): sprites submitted and culled, instances drawn, draw calls into
    // the target, and the persistent instance buffer.
    const BatcherOverlayInfo& b = frame.batcher;
    ImGui::Separator();
    ImGui::Text("Sprites %zu, culled %zu", b.sprites, b.culled);
    ImGui::Text("Quads %zu, draws %llu", b.quads, static_cast<unsigned long long>(b.drawCalls));
    ImGui::Text("Instances %zu, grew %llu", b.instanceCapacity,
                static_cast<unsigned long long>(b.instanceGrowths));
    // Depth (M2.2): overlay-layer quads and the nearness range mapped onto the depth buffer.
    ImGui::Text("Overlay quads %zu", b.overlayQuads);
    ImGui::Text("Translucent quads %zu", b.translucentQuads);
    ImGui::Text("Particles %zu", b.particles);
    ImGui::Text("Terrain chunks %zu, quads %zu", b.terrainChunks, b.terrainQuads);
    ImGui::Text("Depth range n %.1f .. %.1f", static_cast<double>(b.nearMin),
                static_cast<double>(b.nearMax));
    // Render (M5.8, §9.12): buffer views, passes with their GPU times, and pass toggles.
    const RenderOverlayInfo& r = frame.render;
    ImGui::Separator();
    ImGui::Text("Lights %zu, light sprites %zu", r.lights, r.lightSprites);
    if (r.view != nullptr) {
        const auto current = static_cast<render::DebugView>(*r.view);
        if (ImGui::BeginCombo("Buffer", render::debugViewName(current))) {
            for (int i = 0; i < render::kDebugViewCount; ++i) {
                const auto view = static_cast<render::DebugView>(i);
                if (ImGui::Selectable(render::debugViewName(view), view == current)) {
                    *r.view = i;
                }
            }
            ImGui::EndCombo();
        }
    }
    for (RenderPassRow& row : r.passes) {
        ImGui::PushID(row.name.data(), row.name.data() + row.name.size());
        ImGui::Checkbox("##on", &row.enabled);
        ImGui::SameLine();
        if (row.gpuMs >= 0.0) {
            ImGui::Text("%.*s %.3f ms", static_cast<int>(row.name.size()), row.name.data(),
                        row.gpuMs);
        } else {
            ImGui::Text("%.*s", static_cast<int>(row.name.size()), row.name.data());
        }
        ImGui::PopID();
    }
    if (!r.problem.empty()) {
        ImGui::TextDisabled("%.*s", static_cast<int>(r.problem.size()), r.problem.data());
    }
    ImGui::End();
}

// The Physics panel (§17, M10.3): counts, the z-span debug draw, the selection's body.
void drawPhysics(const OverlayFrame& frame) {
    if (!beginPanel("Physics", frame.panels.physics, {300.0f, 200.0f})) return;
    const PhysicsOverlayInfo& ph = frame.physics;
    ImGui::Text("Bodies %zu, triggers %zu, wall shapes %zu", ph.bodies, ph.triggers, ph.wallShapes);
    if (ph.draw != nullptr) ImGui::Checkbox("Collision with z-spans", ph.draw);
    ImGui::TextDisabled("Walls blue-grey, ledges orange, boundary red,");
    ImGui::TextDisabled("bodies green, triggers cyan (yellow while entered)");
    ImGui::Separator();
    if (ph.selectedBody.empty()) {
        ImGui::TextDisabled("Select an entity with a Body to see it here");
    } else {
        ImGui::TextUnformatted(ph.selectedBody.data(),
                               ph.selectedBody.data() + ph.selectedBody.size());
    }
    ImGui::End();
}

// The Lights panel (§17, M10.3).
void drawLights(const OverlayFrame& frame) {
    if (!beginPanel("Lights", frame.panels.lights, {340.0f, 300.0f})) return;
    const LightsOverlayInfo& info = frame.lights;
    ImGui::Text("%zu lights", info.rows.size());
    if (info.gizmos != nullptr) {
        ImGui::SameLine();
        ImGui::Checkbox("Gizmos", info.gizmos);
    }
    if (info.solo != kNoEntity) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Unsolo") && info.soloToggle != nullptr)
            *info.soloToggle = info.solo;
    }
    if (ImGui::BeginTable("##lights", 5,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("On");
        ImGui::TableSetupColumn("Light");
        ImGui::TableSetupColumn("Radius");
        ImGui::TableSetupColumn("Intensity");
        ImGui::TableSetupColumn("Solo");
        ImGui::TableHeadersRow();
        for (const LightRow& row : info.rows) {
            ImGui::PushID(static_cast<int>(row.id));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool on = row.enabled;
            if (ImGui::Checkbox("##on", &on) && info.mute != nullptr) *info.mute = row.id;
            ImGui::TableNextColumn();
            const std::string text = row.label + " (" + row.kind + ")";
            if (ImGui::Selectable(text.c_str()) && info.select != nullptr) *info.select = row.id;
            ImGui::TableNextColumn();
            ImGui::Text("%.0f", static_cast<double>(row.radius));
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", static_cast<double>(row.intensity));
            ImGui::TableNextColumn();
            if (ImGui::SmallButton(row.id == info.solo ? "soloed" : "solo") &&
                info.soloToggle != nullptr) {
                *info.soloToggle = row.id;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

// The Assets panel (§17, M10.3).
void drawAssets(const OverlayFrame& frame) {
    if (!beginPanel("Assets", frame.panels.assets, {420.0f, 320.0f})) return;
    const AssetsOverlayInfo& info = frame.assets;
    std::size_t failed = 0;
    for (const AssetRow& r : info.rows) failed += r.failed ? 1 : 0;
    ImGui::Text("%zu assets, %zu loading, %zu missing or broken", info.rows.size(), info.pending,
                failed);
    if (info.filter != nullptr) {
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##assetfilter", "filter by path or type", info.filter);
    }
    if (ImGui::BeginTable("##assets", 5,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("Path");
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("State");
        ImGui::TableSetupColumn("Refs");
        ImGui::TableSetupColumn("");
        ImGui::TableHeadersRow();
        for (const AssetRow& row : info.rows) {
            ImGui::PushID(static_cast<int>(row.id));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (row.failed) ImGui::PushStyleColor(ImGuiCol_Text, 0xff6060ffu);
            ImGui::TextUnformatted(row.path.c_str());
            if (row.failed) ImGui::PopStyleColor();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.kind.data(), row.kind.data() + row.kind.size());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.state.data(), row.state.data() + row.state.size());
            ImGui::TableNextColumn();
            ImGui::Text("%u", row.refs);
            ImGui::TableNextColumn();
            if (row.reloadable && ImGui::SmallButton("reload") && info.reload != nullptr) {
                *info.reload = row.id;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

bool colorEdit(const char* label, glm::u8vec3& c) {
    float f[3] = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f};
    if (!ImGui::ColorEdit3(label, f)) return false;
    c = {static_cast<std::uint8_t>(std::lround(f[0] * 255.0f)),
         static_cast<std::uint8_t>(std::lround(f[1] * 255.0f)),
         static_cast<std::uint8_t>(std::lround(f[2] * 255.0f))};
    return true;
}

// The Environment panel (§17, M7.3): time of day, light, banding, grading and vignette.
void drawEnvironment(const EnvironmentOverlayInfo& info) {
    if (info.environment == nullptr || info.open == nullptr || !*info.open) return;
    scene::Environment& env = *info.environment;
    ImGui::SetNextWindowSize({320.0f, 0.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Environment", info.open, ImGuiWindowFlags_NoSavedSettings)) {
        if (info.load && info.presets && ImGui::BeginCombo("Load preset", "Choose lighting...")) {
            ImGui::TextDisabled("Replaces unsaved settings and changes the save path.");
            const auto paths = info.presets();
            if (paths.empty()) ImGui::TextDisabled("No JSON files in environments/");
            for (const auto& path : paths) {
                if (ImGui::Selectable(path.c_str(), path == info.path)) *info.load = path;
            }
            ImGui::EndCombo();
        }
        if (!info.message.empty())
            ImGui::TextWrapped("%.*s", static_cast<int>(info.message.size()), info.message.data());
        ImGui::Checkbox("Lit", &env.lit);
        ImGui::SliderFloat("Time of day", &env.timeOfDay, 0.0f, 24.0f, "%.2f h");
        ImGui::SliderFloat("Day length", &env.dayMinutes, 0.0f, 60.0f, "%.1f min");
        if (!env.cycle.empty()) {
            ImGui::TextDisabled("%zu cycle keys drive the light and grading", env.cycle.size());
        }
        ImGui::SliderFloat("Noon elevation", &env.noonElevation, 5.0f, 90.0f, "%.0f deg");
        if (ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen)) {
            colorEdit("Sky", env.skyColor);
            colorEdit("Ground", env.groundColor);
            ImGui::SliderFloat("Ambient", &env.ambient, 0.0f, 2.0f);
            colorEdit("Sun", env.sunColor);
            ImGui::SliderFloat("Sun intensity", &env.sunIntensity, 0.0f, 4.0f);
            ImGui::SliderFloat("Sun wrap", &env.sunWrap, 0.0f, 1.0f);
            colorEdit("Moon", env.moonColor);
            ImGui::SliderFloat("Moon intensity", &env.moonIntensity, 0.0f, 2.0f);
            ImGui::Checkbox("Terrain shadows", &env.terrainShadows);
            ImGui::SliderInt("Light bands", &env.lightBands, 0, 16);
            ImGui::SliderFloat("Band dither", &env.bandDither, 0.0f, 2.0f);
        }
        if (ImGui::CollapsingHeader("Atmosphere")) {
            ImGui::SliderFloat("Wind x", &env.windX, -40.0f, 40.0f, "%.1f/s");
            ImGui::SliderFloat("Wind y", &env.windY, -40.0f, 40.0f, "%.1f/s");
            ImGui::SliderFloat("Gusts", &env.windGust, 0.0f, 1.5f, "%.2f");
            ImGui::SliderFloat("Gust rate", &env.windGustHz, 0.0f, 2.0f, "%.2f Hz");
            ImGui::SliderFloat("Gust length", &env.windGustScale, 8.0f, 512.0f, "%.0f");
            ImGui::SliderFloat("Sway per wind", &env.windSway, 1.0f, 60.0f, "%.1f");
            ImGui::SliderFloat("Bloom cap", &env.bloomCap, 0.0f, 64.0f, "%.3f",
                               ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Bloom spread", &env.bloomSpread, 0.0f, 1.0f, "%.3f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Fog cap", &env.fogCap, 0.0f, 1.0f, "%.3f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Shaft cap", &env.shaftCap, 0.0f, 64.0f, "%.3f",
                               ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Grade strength", &env.gradeStrength, 0.0f, 1.0f, "%.3f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Exposure (EV)", &env.exposure, -8.0f, 8.0f, "%.3f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Fog density", &env.fogDensity, 0.0f, 0.5f);
            ImGui::SliderFloat("Fog height", &env.fogHeight, -16.0f, 96.0f);
            ImGui::SliderFloat("Fog max", &env.fogMax, 0.0f, 1.0f);
            colorEdit("Fog colour", env.fogColor);
            ImGui::SliderFloat("Fog noise", &env.fogNoise, 0.0f, 1.0f);
            ImGui::SliderFloat("Fog noise scale", &env.fogNoiseScale, 8.0f, 256.0f);
            ImGui::SliderInt("Fog bands", &env.fogBands, 0, 8);
            ImGui::SliderFloat("Cloud cover", &env.cloudCover, 0.0f, 1.0f);
            ImGui::SliderFloat("Cloud strength", &env.cloudStrength, 0.0f, 1.0f);
            ImGui::SliderFloat("Cloud height", &env.cloudHeight, 32.0f, 1024.0f);
            ImGui::SliderFloat("Cloud scale", &env.cloudScale, 16.0f, 512.0f);
            ImGui::SliderFloat("Cloud softness", &env.cloudSoftness, 0.0f, 0.5f);
            ImGui::SliderFloat("Cloud speed", &env.cloudSpeed, 0.0f, 8.0f);
            ImGui::SliderFloat("Bloom", &env.bloomIntensity, 0.0f, 4.0f);
            ImGui::SliderFloat("Bloom threshold", &env.bloomThreshold, 0.0f, 1.0f);
            ImGui::SliderInt("Bloom bands", &env.bloomBands, 0, 8);
        }
        if (ImGui::CollapsingHeader("Weather")) {
            ImGui::SliderFloat("Rain", &env.rain, 0.0f, 1.0f);
            ImGui::SliderFloat("Snow", &env.snow, 0.0f, 1.0f);
            ImGui::SliderFloat("Leaves", &env.leaves, 0.0f, 1.0f);
            ImGui::SliderFloat("Weather height", &env.weatherHeight, 16.0f, 256.0f);
            colorEdit("Rain colour", env.rainColor);
            colorEdit("Snow colour", env.snowColor);
            colorEdit("Leaf colour", env.leafColor);
            ImGui::SliderFloat("Wetness", &env.wetness, 0.0f, 1.0f);
            ImGui::SliderFloat("Wet specular", &env.wetSpecular, 0.0f, 2.0f);
        }
        if (ImGui::CollapsingHeader("Water")) {
            ImGui::SliderFloat("Reflection", &env.reflectStrength, 0.0f, 1.0f);
            ImGui::SliderFloat("Reflection fade", &env.reflectFade, 0.0f, 1.0f);
            ImGui::SliderFloat("Reflection depth", &env.reflectDepth, 0.0f, 128.0f);
            colorEdit("Water colour", env.waterColor);
            ImGui::SliderFloat("Water tint", &env.reflectTint, 0.0f, 1.0f);
            ImGui::SliderFloat("Ripple", &env.rippleAmplitude, 0.0f, 4.0f, "%.1f px");
            ImGui::SliderFloat("Ripple length", &env.rippleLength, 2.0f, 32.0f, "%.0f rows");
            ImGui::SliderFloat("Ripple rate", &env.rippleHz, 0.0f, 4.0f, "%.2f Hz");
            ImGui::SliderFloat("Glint ripple", &env.waterGlint, 0.0f, 1.0f);
            ImGui::SliderFloat("Sky reflection", &env.waterSky, 0.0f, 1.0f);
        }
        if (ImGui::CollapsingHeader("Sound")) {
            ImGui::TextDisabled("Ambience: %s",
                                env.ambience.empty() ? "none" : env.ambience.c_str());
            ImGui::SliderFloat("Ambience volume", &env.ambienceVolume, 0.0f, 2.0f);
            ImGui::TextDisabled("Music: %s", env.music.empty() ? "none" : env.music.c_str());
            ImGui::SliderFloat("Music volume", &env.musicVolume, 0.0f, 2.0f);
            ImGui::SliderFloat("Music fade", &env.musicFade, 0.0f, 10.0f, "%.1f s");
            ImGui::SliderFloat("Muffle", &env.muffle, 0.0f, 1.0f);
            ImGui::SliderFloat("Reverb", &env.reverb, 0.0f, 1.0f);
            ImGui::SliderFloat("Reverb room", &env.reverbRoom, 0.0f, 1.0f);
            ImGui::SliderFloat("Reverb damping", &env.reverbDamping, 0.0f, 1.0f);
        }
        if (ImGui::CollapsingHeader("Grading")) {
            ImGui::TextDisabled("LUT A: %s",
                                env.gradeLut.empty() ? "identity" : env.gradeLut.c_str());
            ImGui::TextDisabled("LUT B: %s",
                                env.gradeLutB.empty() ? "none" : env.gradeLutB.c_str());
            ImGui::SliderFloat("Blend", &env.gradeBlend, 0.0f, 1.0f);
            ImGui::SliderFloat("Vignette", &env.vignetteStrength, 0.0f, 1.0f);
            colorEdit("Vignette colour", env.vignetteColor);
            ImGui::SliderFloat("Vignette inner", &env.vignetteInner, 0.0f, 0.95f);
            ImGui::SliderInt("Vignette bands", &env.vignetteBands, 1, 8);
        }
        if (info.savedJson != nullptr && ImGui::Button("Save preset")) {
            *info.savedJson = scene::environmentToJson(env);
            if (info.save != nullptr) *info.save = true;
        }
        if (!info.path.empty()) {
            ImGui::SameLine();
            ImGui::TextDisabled("%.*s", static_cast<int>(info.path.size()), info.path.data());
        }
    }
    ImGui::End();
}

// The Viewport panel (§17, M10.1): the target at the largest integer scale that fits, centred;
// a left click inside the view reports its framebuffer pixel.
void drawViewport(const ViewportOverlayInfo& info) {
    if (info.open == nullptr || !*info.open || info.texture == 0 || info.viewSize.x <= 0 ||
        info.viewSize.y <= 0) {
        return;
    }
    ImGui::SetNextWindowSize({520.0f, 340.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Viewport", info.open, ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const float k = ImGui::GetIO().DisplayFramebufferScale.x > 0.0f
                            ? ImGui::GetIO().DisplayFramebufferScale.x
                            : 1.0f;
        // Whole device pixels per target pixel, at least 1.
        const int scale = std::max(
            1, static_cast<int>(std::min(avail.x * k / float(info.viewSize.x),
                                         (avail.y - ImGui::GetTextLineHeightWithSpacing()) * k /
                                             float(info.viewSize.y))));
        const ImVec2 size{float(info.viewSize.x * scale) / k, float(info.viewSize.y * scale) / k};
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        const ImVec2 at{std::floor(cursor.x + std::max(0.0f, (avail.x - size.x) * 0.5f)), cursor.y};
        ImGui::SetCursorScreenPos(at);
        // GL textures have their origin at the bottom: v runs from the top row down.
        const glm::vec2 ts = glm::vec2(info.textureSize);
        const ImVec2 uv0{float(info.viewPos.x) / ts.x, 1.0f - float(info.viewPos.y) / ts.y};
        const ImVec2 uv1{float(info.viewPos.x + info.viewSize.x) / ts.x,
                         1.0f - float(info.viewPos.y + info.viewSize.y) / ts.y};
        ImGui::Image(static_cast<ImTextureID>(info.texture), size, uv0, uv1);
        const float px = size.x / float(info.viewSize.x); // points per target pixel
        if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            info.clicked != nullptr) {
            const ImVec2 m = ImGui::GetMousePos();
            const glm::ivec2 p{static_cast<int>(std::floor((m.x - at.x) / px)),
                               static_cast<int>(std::floor((m.y - at.y) / px))};
            *info.clicked = p + info.viewPos;
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        for (const glm::ivec4& r : info.selection) {
            const float x = at.x + float(r.x - info.viewPos.x) * px;
            const float y = at.y + float(r.y - info.viewPos.y) * px;
            draw->AddRect({x, y}, {x + float(r.z) * px, y + float(r.w) * px}, 0xff30d0ffu);
        }
        if (info.selectionText.empty()) {
            ImGui::TextDisabled("Click a sprite to select it");
        } else {
            ImGui::TextUnformatted(info.selectionText.data(),
                                   info.selectionText.data() + info.selectionText.size());
        }
    }
    ImGui::End();
}

void drawEntities(const EntitiesOverlayInfo& info) {
    if (info.open == nullptr || !*info.open) return;
    ImGui::SetNextWindowSize({300.0f, 320.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Entities", info.open)) {
        if (info.filter != nullptr) {
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##filter", "filter: name, component, #id", info.filter);
        }
        ImGui::TextDisabled("%zu of %zu entities", info.rows.size(), info.total);
        if (info.prefabPath != nullptr && info.spawn != nullptr) {
            ImGui::SetNextItemWidth(-60.0f);
            ImGui::InputTextWithHint("##prefab", "prefabs/thing.json", info.prefabPath);
            ImGui::SameLine();
            if (ImGui::Button("Spawn")) *info.spawn = true;
        }
        if (info.destroy != nullptr && info.selected != kNoEntity) {
            if (ImGui::Button("Delete selected")) *info.destroy = info.selected;
        }
        if (!info.message.empty()) {
            ImGui::TextWrapped("%.*s", static_cast<int>(info.message.size()), info.message.data());
        }
        ImGui::Separator();
        if (ImGui::BeginChild("##rows")) {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(info.rows.size()));
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    const EntityRow& row = info.rows[static_cast<std::size_t>(i)];
                    ImGui::PushID(static_cast<int>(row.id));
                    if (ImGui::Selectable(row.label.c_str(), row.id == info.selected) &&
                        info.select != nullptr) {
                        *info.select = row.id;
                    }
                    ImGui::PopID();
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

// "#rrggbb" or "#aarrggbb" (Tiled's order) as RGBA floats; white when it does not parse.
void hexToFloats(const std::string& text, float out[4]) {
    std::string t = text.starts_with('#') ? text.substr(1) : text;
    unsigned v = 0xffffffffu;
    if ((t.size() == 6 || t.size() == 8) && std::all_of(t.begin(), t.end(), [](char c) {
            return std::isxdigit(static_cast<unsigned char>(c));
        })) {
        v = static_cast<unsigned>(std::stoul(t, nullptr, 16));
        if (t.size() == 6) v |= 0xff000000u;
    }
    out[0] = float((v >> 16) & 0xffu) / 255.0f;
    out[1] = float((v >> 8) & 0xffu) / 255.0f;
    out[2] = float(v & 0xffu) / 255.0f;
    out[3] = float((v >> 24) & 0xffu) / 255.0f;
}

std::string floatsToHex(const float c[4]) {
    const auto b = [](float f) {
        return static_cast<unsigned>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f));
    };
    char text[16];
    if (b(c[3]) == 255) {
        SDL_snprintf(text, sizeof(text), "#%02x%02x%02x", b(c[0]), b(c[1]), b(c[2]));
    } else {
        SDL_snprintf(text, sizeof(text), "#%02x%02x%02x%02x", b(c[3]), b(c[0]), b(c[1]), b(c[2]));
    }
    return text;
}

// One field's widget; a change is written into *edit.
bool fieldWidget(const scene::InspectedField& f, scene::FieldValue& out) {
    using scene::FieldValue;
    using scene::FieldWidget;
    const char* label = f.name.c_str();
    switch (f.widget) {
    case FieldWidget::Bool: {
        bool v = f.value.flag;
        if (!ImGui::Checkbox(label, &v)) return false;
        out = FieldValue::ofBool(v);
        return true;
    }
    case FieldWidget::Int: {
        int v = static_cast<int>(f.value.number);
        if (!ImGui::InputInt(label, &v)) return false;
        out = FieldValue::ofNumber(double(v));
        return true;
    }
    case FieldWidget::Float: {
        float v = static_cast<float>(f.value.number);
        if (!ImGui::DragFloat(label, &v, 0.05f)) return false;
        out = FieldValue::ofNumber(double(v));
        return true;
    }
    case FieldWidget::Vec2:
    case FieldWidget::Vec3: {
        float v[3] = {0.0f, 0.0f, 0.0f};
        const std::size_t n = f.widget == FieldWidget::Vec2 ? 2 : 3;
        for (std::size_t i = 0; i < n && i < f.value.list.size(); ++i)
            v[i] = float(f.value.list[i]);
        const bool changed =
            n == 2 ? ImGui::DragFloat2(label, v, 0.05f) : ImGui::DragFloat3(label, v, 0.05f);
        if (!changed) return false;
        std::vector<double> list(v, v + n);
        out = FieldValue::ofList(std::move(list));
        return true;
    }
    case FieldWidget::IVec2: {
        int v[2] = {0, 0};
        for (std::size_t i = 0; i < 2 && i < f.value.list.size(); ++i) v[i] = int(f.value.list[i]);
        if (!ImGui::DragInt2(label, v)) return false;
        out = FieldValue::ofList({double(v[0]), double(v[1])});
        return true;
    }
    case FieldWidget::Colour: {
        float c[4];
        hexToFloats(f.value.text, c);
        if (!ImGui::ColorEdit4(label, c, ImGuiColorEditFlags_Uint8)) return false;
        out = FieldValue::ofText(floatsToHex(c));
        return true;
    }
    case FieldWidget::Enum: {
        if (f.enumInfo == nullptr) break;
        bool changed = false;
        if (ImGui::BeginCombo(label, f.value.text.c_str())) {
            for (const auto& [name, value] : f.enumInfo->values) {
                if (ImGui::Selectable(name.c_str(), name == f.value.text)) {
                    out = FieldValue::ofText(name);
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    case FieldWidget::Text:
    case FieldWidget::Asset: {
        std::string text = f.value.text;
        if (!ImGui::InputText(label, &text, ImGuiInputTextFlags_EnterReturnsTrue)) return false;
        out = FieldValue::ofText(std::move(text));
        return true;
    }
    case FieldWidget::Other:
        break;
    }
    ImGui::TextDisabled("%s %s", label, f.value.text.c_str());
    return false;
}

void drawInspector(const InspectorOverlayInfo& info, EffectEditor& effects) {
    if (info.open == nullptr || !*info.open) return;
    ImGui::SetNextWindowSize({320.0f, 420.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Inspector", info.open)) {
        if (info.title.empty()) {
            ImGui::TextDisabled("Select an entity in the Viewport or the Entities list");
        } else {
            ImGui::TextUnformatted(info.title.data(), info.title.data() + info.title.size());
            if (info.prefabPath != nullptr && info.save != nullptr) {
                ImGui::SetNextItemWidth(-90.0f);
                ImGui::InputTextWithHint("##saveprefab", "prefabs/thing.json", info.prefabPath);
                ImGui::SameLine();
                if (ImGui::Button("Save prefab")) *info.save = true;
            }
            ImGui::PushID(info.animator);
            drawTimeline(info, &effects);
            ImGui::PopID();
            for (const scene::InspectedComponent& c : info.components) {
                if (!ImGui::CollapsingHeader(c.type.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
                    continue;
                ImGui::PushID(c.type.c_str());
                if (c.fields.empty()) ImGui::TextDisabled("(tag)");
                for (const scene::InspectedField& f : c.fields) {
                    scene::FieldValue value;
                    if (fieldWidget(f, value) && info.edits != nullptr) {
                        info.edits->push_back({c.type, f.name, std::move(value)});
                    }
                }
                ImGui::PopID();
            }
        }
    }
    ImGui::End();
}

} // namespace

void DebugOverlay::drawConsole(const ConsoleOverlayInfo& info) {
    if (info.open == nullptr || !*info.open) return;
    // Read what was written since the last frame; keep the same bound as the log.
    for (log::Entry& e : log::history(consoleSeq_)) {
        consoleSeq_ = e.seq;
        consoleEntries_.push_back(std::move(e));
    }
    if (consoleEntries_.size() > log::kHistory) {
        consoleEntries_.erase(consoleEntries_.begin(),
                              consoleEntries_.end() - static_cast<std::ptrdiff_t>(log::kHistory));
    }
    ImGui::SetNextWindowSize({560.0f, 240.0f}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Console", info.open)) {
        ImGui::Checkbox("Info", &consoleFilter_.info);
        ImGui::SameLine();
        ImGui::Checkbox("Warnings", &consoleFilter_.warn);
        ImGui::SameLine();
        ImGui::Checkbox("Errors", &consoleFilter_.error);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0f);
        ImGui::InputTextWithHint("##filter", "filter", consoleText_.data(), consoleText_.size());
        consoleFilter_.text = consoleText_.c_str();
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            consoleEntries_.clear();
            log::clearHistory();
        }
        ImGui::SameLine();
        ImGui::Checkbox("Follow", &consoleFollow_);
        ImGui::Separator();
        const float lineHeight =
            info.luaLines != nullptr ? ImGui::GetFrameHeightWithSpacing() : 0.0f;
        if (ImGui::BeginChild("##log", {0.0f, -lineHeight}, ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar)) {
            for (const log::Entry& e : consoleEntries_) {
                if (!consoleFilter_.matches(e)) continue;
                const ImU32 colour = e.level == log::Level::Error  ? 0xff6060ffu
                                     : e.level == log::Level::Warn ? 0xff40c0ffu
                                                                   : 0xffd0d0d0u;
                ImGui::PushStyleColor(ImGuiCol_Text, colour);
                ImGui::TextUnformatted(e.text.data(), e.text.data() + e.text.size());
                ImGui::PopStyleColor();
            }
            if (consoleFollow_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) {
                ImGui::SetScrollHereY(1.0f);
            }
        }
        ImGui::EndChild();
        if (info.luaLines != nullptr) {
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputTextWithHint("##lua", "lua", consoleLua_.data(), consoleLua_.size(),
                                         ImGuiInputTextFlags_EnterReturnsTrue)) {
                const std::string line = consoleLua_.c_str();
                if (!line.empty()) info.luaLines->push_back(line);
                std::fill(consoleLua_.begin(), consoleLua_.end(), '\0');
                ImGui::SetKeyboardFocusHere(-1);
            }
        }
    }
    ImGui::End();
}

std::unique_ptr<DebugOverlay> DebugOverlay::create(const platform::Window& window) {
    IMGUI_CHECKVERSION();
    auto overlay = std::unique_ptr<DebugOverlay>(new DebugOverlay());
    overlay->context_ = ImGui::CreateContext();
    ContextScope scope(overlay->context_);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename = nullptr; // no imgui.ini in the working directory; layouts come later
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();

    overlay->platformInit_ = ImGui_ImplSDL3_InitForOpenGL(window.sdlWindow(), window.glContext());
    if (!overlay->platformInit_) {
        log::error("ImGui SDL3 backend initialisation failed");
        return nullptr;
    }
    overlay->rendererInit_ = ImGui_ImplOpenGL3_Init(kGlslVersion);
    if (!overlay->rendererInit_) {
        log::error("ImGui OpenGL3 backend initialisation failed");
        return nullptr;
    }
    log::info("ImGui {} overlay ready (F1)", ImGui::GetVersion());
    return overlay;
}

DebugOverlay::~DebugOverlay() {
    if (!context_) return;
    {
        ContextScope scope(context_);
        if (rendererInit_) ImGui_ImplOpenGL3_Shutdown();
        if (platformInit_) ImGui_ImplSDL3_Shutdown();
    }
    ImGui::DestroyContext(context_);
}

void DebugOverlay::setVisible(bool visible) {
    if (visible == visible_) return;
    visible_ = visible;
    if (!visible) effects_.hide();
    if (visible_) {
        // Input was not forwarded while hidden: forget any key or button ImGui still thinks is
        // held.
        ContextScope scope(context_);
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
}

bool DebugOverlay::windowDrawn(std::string_view title) const {
    ContextScope scope(context_);
    const ImGuiWindow* w = ImGui::FindWindowByName(std::string(title).c_str());
    return w != nullptr && w->Active; // as the last frame left it
}

bool DebugOverlay::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F1) {
        if (!event.key.repeat) setVisible(!visible_);
        return true;
    }
    if (event.type == SDL_EVENT_KEY_UP && event.key.key == SDLK_F1) return true;

    // While hidden, ImGui runs no frames, so it must not queue events either.
    if (!visible_) return false;

    ContextScope scope(context_);
    ImGui_ImplSDL3_ProcessEvent(&event);
    const ImGuiIO& io = ImGui::GetIO();
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
        return io.WantCaptureKeyboard;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        return io.WantCaptureMouse;
    default:
        return false;
    }
}

// The Database panel (§17, M11.5): records of one type as a table and as a form. Every edit
// goes to the RecordDb at once and is validated; Save writes the changed files.
void DebugOverlay::drawDatabase(const DatabaseOverlayInfo& info,
                                const InspectorOverlayInfo& inspector, const assets::Vfs* files) {
    if (info.open == nullptr || !*info.open) return;
    ImGui::SetNextWindowSize({560.0f, 360.0f}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Database", info.open)) {
        ImGui::End();
        return;
    }
    data::RecordDb* db = info.db;
    if (db == nullptr || db->types().empty()) {
        ImGui::TextDisabled("No record types are registered (Engine::records().registerType).");
        ImGui::End();
        return;
    }
    auto& [dbType_, dbRecord_, dbFilter_, dbNewId_, dbMessage_, dbRename_] = database_;
    if (db->type(dbType_) == nullptr) {
        dbType_ = db->types().front().name;
        dbRecord_.clear();
    }
    bool edited = false;
    const auto note = [&](bool ok, const std::string& error) {
        dbMessage_ = ok ? std::string() : error;
        edited = edited || ok;
    };

    const bool focusIssue = database_.drawValidation(*db);
    // The toolbar: type, search, save.
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::BeginCombo("##dbtype", dbType_.c_str())) {
        for (const data::RecordTypeInfo& t : db->types()) {
            if (ImGui::Selectable(t.name.c_str(), t.name == dbType_)) {
                dbType_ = t.name;
                dbRecord_.clear();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(160.0f);
    ImGui::InputTextWithHint("##dbfilter", "search", &dbFilter_);
    ImGui::SameLine();
    ImGui::BeginDisabled(!db->dirty());
    if (ImGui::Button("Save")) {
        std::string error;
        dbRename_.reset();
        const auto written = db->save(&error);
        dbMessage_ = error.empty() ? std::format("saved {} file(s)", written.size()) : error;
    }
    ImGui::EndDisabled();
    if (db->dirty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%zu unsaved file(s)", db->dirtyFiles().size());
    }

    // New, duplicate, inherit, delete.
    ImGui::SetNextItemWidth(140.0f);
    ImGui::InputTextWithHint("##dbnewid", "new id", &dbNewId_);
    const bool haveRecord = db->contains(dbType_, dbRecord_);
    std::string error;
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        const bool ok = db->create(dbType_, dbNewId_, {}, &error);
        note(ok, error);
        if (ok) dbRecord_ = dbNewId_;
    }
    ImGui::BeginDisabled(!haveRecord);
    ImGui::SameLine();
    if (ImGui::Button("Duplicate")) {
        const bool ok = db->duplicate(dbType_, dbRecord_, dbNewId_, &error);
        note(ok, error);
        if (ok) dbRecord_ = dbNewId_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Inherit")) {
        const bool ok = db->inherit(dbType_, dbRecord_, dbNewId_, &error);
        note(ok, error);
        if (ok) dbRecord_ = dbNewId_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete")) {
        note(db->remove(dbType_, dbRecord_), "");
        dbRecord_.clear();
    }
    ImGui::EndDisabled();
    if (!dbMessage_.empty())
        ImGui::TextColored({1.0f, 0.55f, 0.4f, 1.0f}, "%s", dbMessage_.c_str());

    if (dbRename_ &&
        (dbRename_->type != dbType_ || dbRename_->from != dbRecord_ || dbRename_->to != dbNewId_))
        dbRename_.reset();
    const data::RecordTypeInfo& type = *db->type(dbType_);
    const auto entries = db->list(dbType_, dbFilter_);
    if (ImGui::BeginTabBar("##dbviews")) {
        // Table view: one row per record, one column per field (inherited values dimmed).
        if (ImGui::BeginTabItem("Table")) {
            const int columns = static_cast<int>(type.fields.size()) + 2;
            if (ImGui::BeginTable("##dbtable", columns,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_ScrollX | ImGuiTableFlags_Borders |
                                      ImGuiTableFlags_SizingFixedFit)) {
                ImGui::TableSetupColumn("id");
                ImGui::TableSetupColumn("base");
                for (const auto& f : type.fields) ImGui::TableSetupColumn(f.name.c_str());
                ImGui::TableHeadersRow();
                for (const auto& e : entries) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    const bool problem = !db->issuesFor(e.id, dbType_).empty();
                    if (problem) ImGui::PushStyleColor(ImGuiCol_Text, 0xff6060ffu);
                    if (ImGui::Selectable(e.id.c_str(), e.id == dbRecord_,
                                          ImGuiSelectableFlags_SpanAllColumns)) {
                        dbRecord_ = e.id;
                    }
                    if (problem) ImGui::PopStyleColor();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(e.base.c_str());
                    for (const auto& f : type.fields) {
                        ImGui::TableNextColumn();
                        bool own = false;
                        const auto v = db->value(dbType_, e.id, f.name, &own);
                        if (!v) continue;
                        std::string text = scene::FieldValue::Kind::Bool == v->kind
                                               ? (v->flag ? "true" : "false")
                                           : scene::FieldValue::Kind::Text == v->kind
                                               ? v->text
                                               : data::recordFieldToJson(*v, f.widget).dump();
                        if (own) {
                            ImGui::TextUnformatted(text.c_str());
                        } else {
                            ImGui::TextDisabled("%s", text.c_str());
                        }
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        // Form view: the list on the left, the selected record's fields on the right.
        const auto focusForm = (focusIssue || actorPanel_.openForm || questPanel_.openForm)
                                   ? ImGuiTabItemFlags_SetSelected
                                   : ImGuiTabItemFlags_None;
        actorPanel_.openForm = false;
        questPanel_.openForm = false;
        if (ImGui::BeginTabItem("Form", nullptr, focusForm)) {
            ImGui::BeginChild("##dblist", {150.0f, 0.0f}, ImGuiChildFlags_Borders);
            for (const auto& e : entries) {
                const bool problem = !db->issuesFor(e.id, dbType_).empty();
                if (problem) ImGui::PushStyleColor(ImGuiCol_Text, 0xff6060ffu);
                if (ImGui::Selectable(e.id.c_str(), e.id == dbRecord_)) dbRecord_ = e.id;
                if (problem) ImGui::PopStyleColor();
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("##dbform", {0.0f, 0.0f});
            if (db->contains(dbType_, dbRecord_)) {
                const std::string& id = dbRecord_;
                ImGui::Text("%s %s", dbType_.c_str(), id.c_str());
                // The base: any other record of the type.
                const std::string base = db->base(dbType_, id);
                if (ImGui::BeginCombo("base", base.empty() ? "(none)" : base.c_str())) {
                    if (ImGui::Selectable("(none)", base.empty())) {
                        note(db->setBase(dbType_, id, "", &error), error);
                    }
                    for (const auto& e : db->list(dbType_)) {
                        if (e.id == id) continue;
                        if (ImGui::Selectable(e.id.c_str(), e.id == base)) {
                            note(db->setBase(dbType_, id, e.id, &error), error);
                        }
                    }
                    ImGui::EndCombo();
                }
                for (const auto& f : type.fields) {
                    if (f.name == "id") continue;
                    ImGui::PushID(f.name.c_str());
                    bool own = false;
                    scene::FieldValue v =
                        db->value(dbType_, id, f.name, &own).value_or(f.defaultValue);
                    if (!own) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.6f);
                    bool changed = false;
                    const char* label = f.name.c_str();
                    if (!f.refType.empty()) {
                        if (ImGui::BeginCombo(label, v.text.empty() ? "(none)" : v.text.c_str())) {
                            if (ImGui::Selectable("(none)", v.text.empty())) {
                                v.text.clear();
                                changed = true;
                            }
                            for (const auto& e : db->list(f.refType)) {
                                if (ImGui::Selectable(e.id.c_str(), e.id == v.text)) {
                                    v.text = e.id;
                                    changed = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                    } else if (f.widget == scene::FieldWidget::Bool) {
                        changed = ImGui::Checkbox(label, &v.flag);
                    } else if (f.widget == scene::FieldWidget::Int) {
                        int n = static_cast<int>(v.number);
                        changed = ImGui::InputInt(label, &n);
                        v.number = n;
                    } else if (f.widget == scene::FieldWidget::Float) {
                        float x = static_cast<float>(v.number);
                        changed = ImGui::InputFloat(label, &x, 0.0f, 0.0f, "%.3g");
                        v.number = static_cast<double>(x);
                    } else if (f.widget == scene::FieldWidget::Enum && f.enumInfo != nullptr) {
                        if (ImGui::BeginCombo(label, v.text.c_str())) {
                            for (const auto& [name, value] : f.enumInfo->values) {
                                if (ImGui::Selectable(name.c_str(), name == v.text)) {
                                    v = scene::FieldValue::ofText(name);
                                    changed = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                    } else if (v.kind == scene::FieldValue::Kind::Text) {
                        changed = ImGui::InputText(label, &v.text);
                    } else {
                        const std::string text = data::recordFieldToJson(v, f.widget).dump();
                        ImGui::LabelText(label, "%s", text.c_str());
                    }
                    if (!own) ImGui::PopStyleVar();
                    if (changed) note(db->setField(dbType_, id, f.name, v, &error), error);
                    if (own) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("reset"))
                            note(db->resetField(dbType_, id, f.name), "");
                    }
                    // Inline validation: the problems naming this field.
                    for (const data::Issue& issue : db->issuesFor(id, dbType_)) {
                        if (issue.message.find(" " + f.name + " ") != std::string::npos ||
                            issue.message.find(": " + f.name + ":") != std::string::npos) {
                            ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "%s",
                                               issue.message.c_str());
                        }
                    }
                    ImGui::PopID();
                }
                for (const data::Issue& issue : db->issuesFor(id, dbType_)) {
                    if (issue.message.find("base") != std::string::npos) {
                        ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "%s", issue.message.c_str());
                    }
                }
            } else {
                ImGui::TextDisabled("Select a record, or type an id and press New.");
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (db->type("EnemyDef") && ImGui::BeginTabItem("Actor trial")) {
            actorPanel_.draw(*db, database_, inspector);
            ImGui::EndTabItem();
        }
        if (files && db->type("QuestDef") && ImGui::BeginTabItem("Quest flow")) {
            questPanel_.draw(*db, database_, *files);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Relationships")) {
            if (database_.drawRelationships(db)) edited = true;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (edited) {
        questPanel_.invalidate();
        actorPanel_.trial.reset();
        actorPanel_.error.clear();
        dbRename_.reset();
        db->validate();
    }
    ImGui::End();
}

bool DebugOverlay::previewRunning() {
    return workspace_ && workspace_->preview && workspace_->preview->running();
}

void DebugOverlay::render(const OverlayFrame& frame) {
    OBSKUR_ZONE("Editor panels");
    if (!visible_ || frame.stats == nullptr) return;

    ContextScope scope(context_);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    // The dockspace with a see-through centre, where the game frame shows (§17). The first frame
    // lays it out: the Viewport and Environment panels on the right, the Console along the
    // bottom; panels can then be dragged anywhere.
    const ImGuiID dock = ImGui::GetID("obskur_dockspace");
    if (!layoutDone_) {
        layoutDone_ = true;
        const ImGuiViewport* main = ImGui::GetMainViewport();
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock,
                                  static_cast<ImGuiDockNodeFlags>(ImGuiDockNodeFlags_DockSpace) |
                                      ImGuiDockNodeFlags_PassthruCentralNode);
        ImGui::DockBuilderSetNodeSize(dock, main->WorkSize);
        ImGuiID centre = dock;
        const ImGuiID right =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, 0.42f, nullptr, &centre);
        const ImGuiID bottom =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, 0.3f, nullptr, &centre);
        ImGui::DockBuilderDockWindow("Viewport", right);
        ImGui::DockBuilderDockWindow("Environment", right);
        ImGui::DockBuilderDockWindow("Console", bottom);
        const ImGuiID left =
            ImGui::DockBuilderSplitNode(centre, ImGuiDir_Left, 0.3f, nullptr, &centre);
        ImGui::DockBuilderDockWindow("Entities", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Lights", left);
        ImGui::DockBuilderDockWindow("Render", right);
        ImGui::DockBuilderDockWindow("Physics", right);
        ImGui::DockBuilderDockWindow("Assets", bottom);
        ImGui::DockBuilderDockWindow("Database", bottom);
        ImGui::DockBuilderDockWindow("Profiler", bottom);
        ImGui::DockBuilderFinish(dock);
    }
    ImGui::DockSpaceOverViewport(dock, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
    // The stats window sits in the see-through centre's corner, clear of the docked panels.
    ImVec2 corner = ImGui::GetMainViewport()->WorkPos;
    if (const ImGuiDockNode* centre = ImGui::DockBuilderGetCentralNode(dock)) corner = centre->Pos;
    drawStats(frame, corner, showRpg_, showWorld_, showHud_, showTimeline_);
    drawProfiler(frame);
    drawRender(frame);
    drawPhysics(frame);
    drawLights(frame);
    drawAssets(frame);
    drawDatabase(frame.database, frame.inspector, frame.world.files);
    drawEnvironment(frame.environment);
    drawViewport(frame.viewport);
    if (showWorld_) drawWorld(frame, workspace_, showWorld_);
    if (showHud_) drawHudEditor(frame, hudEditor_, showHud_);
    if (showTimeline_) drawTimelineEditor(frame, timelineEditor_, showTimeline_);
    drawConsole(frame.console);
    drawEntities(frame.entities);
    effects_.visible = false;
    drawInspector(frame.inspector, effects_);
    if (!effects_.visible) effects_.hide();
    // The physics debug draw goes under the windows, over the game frame. ImGui works in window
    // points, the lines in device pixels.
    if (!frame.physics.lines.empty() || !frame.physics.labels.empty()) {
        const ImVec2 k = ImGui::GetIO().DisplayFramebufferScale;
        const auto at = [k](glm::vec2 p) {
            return ImVec2(p.x / (k.x > 0.0f ? k.x : 1.0f), p.y / (k.y > 0.0f ? k.y : 1.0f));
        };
        ImDrawList* draw = ImGui::GetBackgroundDrawList();
        for (const OverlayLine& l : frame.physics.lines) draw->AddLine(at(l.a), at(l.b), l.colour);
        for (const OverlayLabel& l : frame.physics.labels) {
            draw->AddText(at(l.at), l.colour, l.text.data(), l.text.data() + l.text.size());
        }
    }

    if (showRpg_ && frame.rpgTools) frame.rpgTools();
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ++renderedFrames_;
}

} // namespace obskur::editor
