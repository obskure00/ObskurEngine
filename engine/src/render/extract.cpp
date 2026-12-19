#include "render/extract.hpp"

#include "core/projection.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/composition.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/fx/weather.hpp"
#include "sim/fx/wind.hpp"
#include "sim/particles/particles.hpp"
#include "sim/scene/cutaway.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace obskur::render {

namespace {

struct Item {
    std::uint64_t key; // layer, pipeline, entity id: the draw order
    std::uint32_t sub; // the particle's index in its pool (0 for sprites)
    float nearness;    // of the foot point: translucent quads draw far to near (§9.9)
    QuadInstance quad;
};

std::uint64_t layerOf(const Item& item) {
    return item.key >> 40;
}

} // namespace

glm::vec3 interpolate(glm::vec3 previous, glm::vec3 current, float alpha) {
    return previous + (current - previous) * alpha;
}

// The colour of a particle at t ∈ [0, 1] of its life.
static glm::u8vec4 particleColor(glm::u8vec4 a, glm::u8vec4 b, float t) {
    const glm::vec4 c = glm::mix(glm::vec4(a), glm::vec4(b), t);
    return glm::u8vec4(glm::clamp(glm::round(c), glm::vec4(0.0f), glm::vec4(255.0f)));
}

std::optional<QuadInstance> reflectionQuad(glm::ivec2 at, glm::ivec2 pivot,
                                           const AtlasRegion& region, float footZ,
                                           const scene::Environment& env, glm::ivec2 target,
                                           float density) {
    if (env.reflectStrength <= 0.0f || region.size.x <= 0 || region.size.y <= 0) return {};
    const int h = region.size.y;
    const int footRow = at.y + pivot.y;
    // Sprite row r mirrors to row 2·footRow + 1 + d − r, where d = round(2·(footZ − water z))
    // runs from 0 (water at the foot) to 2·reflectDepth.
    const int depth =
        static_cast<int>(std::ceil(2.0f * density * std::clamp(env.reflectDepth, 0.0f, 512.0f)));
    const int pad = static_cast<int>(std::ceil(std::clamp(env.rippleAmplitude, 0.0f, 16.0f)));
    const glm::ivec2 pos{at.x - pad, 2 * footRow + 2 - at.y - h};
    const glm::ivec2 size{region.size.x + 2 * pad, h + depth};
    if (!visibleIn(pos, size, target)) return {};
    QuadInstance q = makeSpriteQuad(pos, region, FlipNone);
    q.rect[2] = static_cast<std::int16_t>(size.x);
    q.rect[3] = static_cast<std::int16_t>(size.y);
    q.plane[0] = footZ;
    q.plane[1] = float(footRow);
    q.plane[2] = float(at.y);
    q.glow = static_cast<std::uint16_t>(pad);
    return q;
}

std::optional<RevealTarget> revealTarget(const scene::Scene& scene, float alpha) {
    const entt::registry& reg = scene.registry();
    entt::entity focus = entt::null;
    for (const auto [e, f, t] : reg.view<const fx::RevealFocus, const scene::Transform>().each()) {
        if (!f.enabled || f.radius <= 0.0f || f.strength <= 0.0f) continue;
        if (focus == entt::null || entt::to_integral(e) < entt::to_integral(focus)) focus = e;
    }
    if (focus == entt::null) return std::nullopt;
    const auto& f = reg.get<fx::RevealFocus>(focus);
    const auto& t = reg.get<scene::Transform>(focus);
    glm::vec3 foot{t.x, t.y, t.z};
    if (const auto* prev = reg.try_get<scene::PreviousTransform>(focus)) {
        foot = render::interpolate({prev->x, prev->y, prev->z}, foot, alpha);
    }
    return RevealTarget{foot, &f};
}

namespace {
// A tall sprite's upper texels can be nearer than the rider's feet even when
// the whole object stands behind the rider. Test the ground plane first.
bool obscures(scene::SpriteKind kind, bool corner, glm::vec3 base, glm::vec3 actor,
              const NearnessPlane& plane) {
    using K = scene::SpriteKind;
    switch (kind) {
    case K::Billboard:
        return base.x + base.y > actor.x + actor.y;
    case K::SouthFace:
        return base.y > actor.y && (!corner || base.x > actor.x);
    case K::EastFace:
        return base.x > actor.x && (!corner || base.y > actor.y);
    case K::Segment:
        return plane.at(project(actor)) > nearness(actor);
    case K::Flat:
        return true; // Horizontal covers retain per-pixel depth.
    }
    return false;
}
} // namespace

// How many times a segment prop draws its image (§4.6).
int segmentCopies(const scene::SegmentProp& seg) {
    if (seg.section <= 0.0f) return 1;
    const float len = glm::length(seg.b);
    return std::max(1, static_cast<int>(std::floor(len / seg.section + 0.5f)));
}

ExtractStats extract(const scene::Scene& scene, const ExtractDesc& desc, FrameArena& arena,
                     RenderList& out) {
    using scene::PreviousTransform;
    using scene::Sprite;
    using scene::SpriteKind;
    using scene::Transform;

    ExtractStats stats;
    const entt::registry& registry = scene.registry();
    const auto view = registry.view<const Transform, const Sprite>();
    // An upper bound: every entity with a Transform and a Sprite, plus segment sections.
    // (Reflective sprites add a reflection each: twice the sprites.)
    std::size_t bound = 2 * view.size_hint();
    for (const auto [e, layers] : registry.view<const scene::SpriteLayers>().each()) {
        bound += layers.layers.size();
    }
    for (const auto [e, seg] : registry.view<const scene::SegmentProp>().each()) {
        bound += static_cast<std::size_t>(segmentCopies(seg) - 1);
    }
    for (const auto [e, pool] : registry.view<const scene::ParticlePool>().each()) {
        bound += pool.size();
    }
    for (const auto& pool : scene.weather().pools) bound += pool.size();
    if (bound == 0) return stats;
    std::span<Item> items = arena.allocateArray<Item>(bound);
    std::size_t count = 0;

    const auto reveal = revealTarget(scene, desc.alpha);
    glm::vec2 focus{};
    int floor = -1;
    if (const auto target = scene.camera().target(); target && registry.valid(*target)) {
        if (const auto* foot = registry.try_get<Transform>(*target)) {
            focus = {foot->x, foot->y};
            floor = world::supportFloor(scene.map(), {focus, foot->z});
        }
    }
    for (const auto [e, t, s] : view.each()) {
        if (!s.visible) continue;
        if (floor >= 0) {
            const auto* cut = registry.try_get<scene::Cutaway>(e);
            if (cut && cut->hides(focus, floor)) continue;
        }
        ++stats.sprites;
        const auto region = spriteFrame(desc.images, desc.sheets, s.image, s.srcPos, s.srcSize);
        if (region.size.x <= 0) {
            ++stats.skipped;
            continue;
        }
        glm::vec3 foot{t.x, t.y, t.z};
        if (const auto* prev = registry.try_get<PreviousTransform>(e)) {
            foot = interpolate({prev->x, prev->y, prev->z}, foot, desc.alpha);
        }

        foot *= desc.artPixelsPerUnit;
        glm::ivec2 pos{0, 0};
        NearnessPlane plane;
        SurfaceKind kind = SurfaceKind::Upright;
        switch (s.kind) {
        case SpriteKind::Billboard:
            pos = billboardSpritePos(foot, s.pivot);
            plane = billboardPlaneAtFoot(foot);
            break;
        case SpriteKind::Flat:
            pos = snapToPixel(foot) - s.pivot;
            plane = flatPlane(foot.z);
            kind = SurfaceKind::Flat;
            break;
        case SpriteKind::SouthFace:
            pos = snapToPixel(foot) - s.pivot;
            plane = southFacePlane(foot.y);
            break;
        case SpriteKind::EastFace:
            pos = snapToPixel(foot) - s.pivot;
            plane = eastFacePlane(foot.x);
            break;
        case SpriteKind::Segment:
            pos = snapToPixel(foot) - s.pivot;
            plane = billboardPlaneAtFoot(foot); // a prop without a segment, or one seen edge-on
            if (const auto* seg = registry.try_get<scene::SegmentProp>(e)) {
                const glm::vec3 b{seg->b * desc.artPixelsPerUnit, 0.0f};
                if (const auto p = planeThrough(foot, foot + b, foot + glm::vec3(0, 0, 1))) {
                    plane = *p;
                }
            }
            break;
        }
        // A segment prop with sections draws its image once per section along the segment.
        int copies = 1;
        glm::vec3 step{0.0f};
        if (s.kind == SpriteKind::Segment) {
            if (const auto* seg = registry.try_get<scene::SegmentProp>(e)) {
                copies = segmentCopies(*seg);
                step = glm::vec3(seg->b * desc.artPixelsPerUnit / float(copies), 0.0f);
            }
        }
        for (int i = 0; i < copies; ++i) {
            glm::ivec2 at = pos;
            if (i > 0) at = snapToPixel(foot + step * float(i)) - s.pivot;
            at -= desc.origin;
            // Wind sway (M8.2): the rect widens by the top row's lean on both sides.
            std::uint32_t sway = 0;
            int pad = 0;
            if (s.sway != 0.0f) {
                const glm::vec3 base = foot + step * float(i);
                sway = swayBits(s.sway * fx::swayAt(scene.zonedEnvironment(),
                                                    {base.x / desc.artPixelsPerUnit,
                                                     base.y / desc.artPixelsPerUnit},
                                                    desc.seconds));
                pad = static_cast<int>(std::ceil(std::abs(swayLean(sway))));
                if (pad == 0) sway = 0;
            }
            if (s.reflect && s.kind == SpriteKind::Billboard && count < items.size()) {
                // Its reflection (M8.5), mirrored about the water the shader finds below.
                if (const auto r =
                        reflectionQuad(at, s.pivot, region, foot.z, scene.zonedEnvironment(),
                                       desc.target, desc.artPixelsPerUnit)) {
                    QuadInstance mirrored = *r;
                    mirrored.uv[2] = static_cast<std::uint16_t>(
                        region.size.x | ((s.flip & FlipX) ? kUvFlipBit : 0));
                    mirrored.tint = packTint(s.tint);
                    mirrored.palette = paletteBits(s.cycle, s.swap);
                    const auto id = static_cast<std::uint64_t>(entt::to_integral(e));
                    items[count++] = {.key =
                                          static_cast<std::uint64_t>(Layer::Reflection) << 40 | id,
                                      .sub = 0,
                                      .nearness = 0.0f,
                                      .quad = mirrored};
                    ++stats.reflections;
                }
            }
            const glm::ivec2 drawn{at.x - pad, at.y};
            const glm::ivec2 drawnSize{region.size.x + 2 * pad, region.size.y};
            const auto* layers = copies == 1 ? registry.try_get<scene::SpriteLayers>(e) : nullptr;
            const bool bodyVisible = visibleIn(drawn, drawnSize, desc.target);
            // A hand item can extend past its owner's frame.
            if (!bodyVisible &&
                (!layers || layers->layers.empty() ||
                 !visibleIn(drawn - region.size, drawnSize + 2 * region.size, desc.target))) {
                ++stats.culled;
                continue;
            }
            if (count == items.size()) break; // more copies than the bound allows
            QuadInstance q = makeSpriteQuad(at, region, s.flip, packTint(s.tint));
            q.glow = glowCode(s.emissiveStrength);
            q.palette = paletteBits(s.cycle, s.swap);
            if (s.reveal && reveal &&
                obscures(s.kind, registry.all_of<scene::RevealCorner>(e), foot,
                         reveal->foot * desc.artPixelsPerUnit, plane))
                q.flags |= kFlagReveal;
            if (s.flash) q.flags |= kFlagFlash;
            if (sway != 0) {
                q.flags |= sway;
                q.rect[0] = static_cast<std::int16_t>(drawn.x);
                q.rect[2] = static_cast<std::int16_t>(drawnSize.x);
            }
            setNearness(q, plane, kind, s.depthBias * desc.artPixelsPerUnit);
            const Layer layer = s.translucent ? Layer::Translucent
                                : s.overlay   ? Layer::Overlay
                                              : Layer::Opaque;
            const auto pipeline = static_cast<std::uint64_t>(pipelineOf(q.flags));
            const auto id = static_cast<std::uint64_t>(entt::to_integral(e));
            if (bodyVisible && desc.picks != nullptr) {
                desc.picks->push_back(
                    {.quad = q, .entity = static_cast<std::uint32_t>(id), .layer = layer});
            }
            const glm::vec3 at3 = foot + step * float(i);
            // With layers (M12.5) the body sits in the middle of the sub-order: layers of
            // negative order draw before it, the rest after, all at its depth.
            constexpr std::uint32_t kBodySub = 1u << 16;
            const std::uint64_t key = static_cast<std::uint64_t>(layer) << 40 | pipeline << 32 | id;
            const float nearness = at3.x + at3.y + at3.z + s.depthBias * desc.artPixelsPerUnit;
            if (bodyVisible)
                items[count++] = {.key = key,
                                  .sub = layers != nullptr ? kBodySub : 0u,
                                  .nearness = nearness,
                                  .quad = q};
            if (layers == nullptr) continue;
            const auto* animator = registry.try_get<anim::Animator>(e);
            const auto* assets = scene.assets();
            const auto* body = animator && assets && animator->sheet == s.image
                                   ? &assets->get<anim::SpriteSheet>(s.image)
                                   : nullptr;
            const int frame = body ? anim::currentFrame(*animator, *body) : -1;
            std::uint32_t index = 0;
            for (const scene::SpriteLayer& l : layers->layers) {
                ++index;
                if (!l.visible || count == items.size()) continue;
                const auto lr = spriteFrame(desc.images, desc.sheets, l.image, s.srcPos, s.srcSize);
                if (lr.size.x <= 0) {
                    ++stats.skipped;
                    continue;
                }
                anim::LayerPlacement pose{.order = l.order};
                if (frame >= 0 && std::string_view(assets->kind(l.image)) ==
                                      assets::AssetTraits<anim::SpriteSheet>::kName) {
                    const auto& part = assets->get<anim::SpriteSheet>(l.image);
                    const auto f = static_cast<std::size_t>(frame);
                    if (f >= part.frames.size()) {
                        ++stats.skipped;
                        continue;
                    }
                    pose = anim::placeLayer(body->frames[f], part.frames[f], l, animator->direction,
                                            s.flip);
                    if (!pose.warning.empty()) {
                        ++stats.skipped;
                        continue;
                    }
                }
                if (!visibleIn(drawn + pose.offset, drawnSize, desc.target)) continue;
                QuadInstance lq = makeSpriteQuad(at + pose.offset, lr, s.flip, packTint(l.tint));
                lq.glow = q.glow;
                lq.palette = paletteBits(s.cycle, l.swap != 0 ? l.swap : s.swap);
                lq.flags = q.flags;
                lq.rect[0] = static_cast<std::int16_t>(drawn.x + pose.offset.x);
                lq.rect[2] = static_cast<std::int16_t>(lr.size.x + 2 * pad);
                setNearness(lq, plane, kind, s.depthBias * desc.artPixelsPerUnit);
                // Orders are small; the list index (below 256) keeps equal orders stable.
                const auto order = static_cast<std::uint32_t>(
                    static_cast<std::int64_t>(kBodySub) + std::int64_t{pose.order} * 256 + index);
                items[count++] = {.key = key, .sub = order, .nearness = nearness, .quad = lq};
                ++stats.layers;
            }
        }
    }

    // Particles (§11, M8.1): billboards centred on their interpolated position; pixel blocks
    // (M8.4) hang from it, so a rain streak trails above its point.
    const auto drawPool = [&](const scene::ParticleEmitter& em, const scene::ParticlePool& pool,
                              std::uint64_t id) {
        if (pool.size() == 0) return;
        const bool pixel = em.image == scene::kParticlePixel;
        AtlasRegion base = desc.pixel;
        if (!pixel) base = em.image < desc.images.size() ? desc.images[em.image] : AtlasRegion{};
        if (base.size.x <= 0 || base.size.y <= 0) return;
        glm::ivec2 frame = base.size;
        if (!pixel && em.frameSize.x > 0 && em.frameSize.y > 0) {
            frame = glm::min(em.frameSize, base.size);
        }
        // The drawn rect: the frame, or the pixel block (the white texel repeats across it).
        const glm::ivec2 rect =
            pixel ? glm::clamp(em.pixelSize, glm::ivec2(1), glm::ivec2(64)) : frame;
        const glm::ivec2 pivot = pixel ? glm::ivec2(rect.x / 2, rect.y - 1) : frame / 2;
        const int frames = std::max(em.frames, 1);
        const Layer layer =
            em.mode == scene::ParticleMode::Translucent ? Layer::Translucent : Layer::Opaque;
        for (std::size_t i = 0; i < pool.size(); ++i) {
            if (count == items.size()) break;
            const glm::vec3 p = interpolate({pool.prevX[i], pool.prevY[i], pool.prevZ[i]},
                                            {pool.x[i], pool.y[i], pool.z[i]}, desc.alpha) *
                                desc.artPixelsPerUnit;
            const glm::ivec2 at = billboardSpritePos(p, pivot) - desc.origin;
            if (!visibleIn(at, rect, desc.target)) {
                ++stats.culled;
                continue;
            }
            const float t = std::clamp(pool.age[i] / pool.life[i], 0.0f, 1.0f);
            AtlasRegion region = base;
            const int f = std::min(static_cast<int>(t * float(frames)), frames - 1);
            if (!pixel) region.pos.x += std::min(f * frame.x, std::max(base.size.x - frame.x, 0));
            region.size = region.capacity = pixel ? base.size : frame;
            QuadInstance q = makeSpriteQuad(at, region, FlipNone,
                                            packTint(particleColor(em.color, em.colorEnd, t)));
            q.rect[2] = static_cast<std::int16_t>(rect.x);
            q.rect[3] = static_cast<std::int16_t>(rect.y);
            if (em.mode == scene::ParticleMode::Emissive) {
                q.flags |= kFlagUnlit;
                q.glow = glowCode(em.emissiveStrength);
            }
            setNearness(q, billboardPlaneAtFoot(p), SurfaceKind::Upright);
            items[count++] = {.key = static_cast<std::uint64_t>(layer) << 40 | id,
                              .sub = static_cast<std::uint32_t>(i),
                              .nearness = p.x + p.y + p.z,
                              .quad = q};
            ++stats.particles;
        }
    };
    const auto particleView =
        registry.view<const scene::ParticleEmitter, const scene::ParticlePool>();
    for (const auto [e, em, pool] : particleView.each()) {
        drawPool(em, pool, static_cast<std::uint64_t>(entt::to_integral(e)));
    }
    // The weather (M8.4), keyed after every entity.
    const fx::WeatherPools& weather = scene.weather();
    for (std::size_t k = 0; k < fx::kWeatherKinds; ++k) {
        const auto em =
            fx::weatherEmitter(scene.zonedEnvironment(), static_cast<fx::WeatherKind>(k));
        drawPool(em, weather.pools[k], 0xFFFFFF00ull + k);
    }

    // Opaque and overlay quads by pipeline, then id; translucent quads far to near (smaller
    // nearness first), ties by id, so blending composes in a stable order.
    std::sort(items.begin(), items.begin() + static_cast<std::ptrdiff_t>(count),
              [](const Item& a, const Item& b) {
                  const std::uint64_t la = layerOf(a);
                  if (la != layerOf(b)) return la < layerOf(b);
                  if (la == static_cast<std::uint64_t>(Layer::Translucent) &&
                      a.nearness != b.nearness) {
                      return a.nearness < b.nearness;
                  }
                  if (a.key != b.key) return a.key < b.key;
                  return a.sub < b.sub;
              });
    for (std::size_t i = 0; i < count; ++i) {
        out.add(items[i].quad, desc.texture, static_cast<Layer>(layerOf(items[i])));
    }
    stats.quads = count;
    return stats;
}

} // namespace obskur::render
