// Per-frame gathering for the render passes: translucent light, backdrops, shafts, the
// heightfield, shadows, lights, reveal, palette and wind. Split from engine.cpp.

#include "app/engine.hpp"

#include "core/log.hpp"
#include "render/extract.hpp"
#include "sim/anim/animator.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/fx/wind.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/shadow.hpp"

#include <glm/trigonometric.hpp>

#if OBSKUR_EDITOR
#include "editor/debug_overlay.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace obskur {

namespace {

// A light's colour in linear space, scaled.
glm::vec3 linearColor(glm::u8vec4 c, float scale) {
    return glm::vec3(scene::srgbToLinear(c.r), scene::srgbToLinear(c.g), scene::srgbToLinear(c.b)) *
           scale;
}

} // namespace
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
        const float density = float(worldLayout_.artPixelsPerUnit);
        foot *= density;
        const glm::vec2 s = project(foot) - glm::vec2(frameOrigin_);
        // Culled to the frame: the band spans its width and slant above the foot.
        const float reach = std::abs(ls.slant) * ls.length * density + ls.width * density;
        if (s.x + reach < 0.0f || s.x - reach > float(frameTarget_.x) || s.y < 0.0f ||
            s.y - ls.length * density > float(frameTarget_.y)) {
            continue;
        }
        if (frameShafts_.size() == render::kMaxLightShafts) break;
        frameShafts_.push_back({.foot = s,
                                .plane = foot.x + foot.y,
                                .width = ls.width * density,
                                .length = ls.length * density,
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
        const float density = float(worldLayout_.artPixelsPerUnit);
        foot *= density;
        const bool circle = o.shape == scene::OccluderShape::Circle;
        frameOccluders_.push_back(
            {.centre = {foot.x, foot.y},
             .halfExtents = (circle ? glm::vec2(o.radius) : o.halfExtents) * density,
             .circle = circle,
             .bottom = foot.z + o.bottom * density,
             .top = foot.z + o.top * density});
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
        const float density = float(worldLayout_.artPixelsPerUnit);
        auto size = scene::blobAtHeight(blob, foot.z - ground);
        size.radius *= density;
        const auto centre = glm::vec3{foot.x, foot.y, ground} * density;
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
                                 .foot = foot * float(worldLayout_.artPixelsPerUnit),
                                 .ground = ground * float(worldLayout_.artPixelsPerUnit),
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
    const float density = float(worldLayout_.artPixelsPerUnit);
    const auto footOf = [&](entt::entity e, const scene::Transform& t) {
        glm::vec3 pos{t.x, t.y, t.z};
        if (const auto* prev = reg.try_get<scene::PreviousTransform>(e)) {
            const glm::vec3 p{prev->x, prev->y, prev->z};
            pos = p + (pos - p) * frameAlpha_;
        }
        return pos * density;
    };
    // Adds a point or spot light at pos; false once the buffer is full.
    const auto add = [&](const scene::Light& light, glm::vec3 pos, std::uint32_t seed) {
        const glm::vec2 s = project(pos) - glm::vec2(frameOrigin_);
        const glm::vec2 half = glm::vec2(1.415f, 1.225f) * light.radius * density;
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
        p.radius = light.radius * density;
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
                    footOf(e, t) + glm::vec3(0.5f * dx, -0.5f * dx,
                                             emitter->height ? *emitter->height * density : up);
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
                                      .zMin = foot.z - ls.below * density,
                                      .zMax = foot.z + ls.above * density});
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
    const float density = float(worldLayout_.artPixelsPerUnit);
    foot *= density;
    const glm::ivec2 at = snapToPixel(foot) - frameOrigin_;
    frameReveal_ = {.centre = {float(at.x) + 0.5f, float(at.y) + 0.5f - f.height * density},
                    .radius = f.radius * density,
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
                  .scale = env.windGustScale * float(worldLayout_.artPixelsPerUnit),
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
        pos *= float(worldLayout_.artPixelsPerUnit);
        radius *= float(worldLayout_.artPixelsPerUnit);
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

} // namespace obskur
