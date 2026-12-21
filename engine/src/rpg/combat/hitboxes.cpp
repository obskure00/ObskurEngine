#include "rpg/combat/hitboxes.hpp"
#include "rpg/combat/hostility.hpp"

#include "rpg/stats/status.hpp"
#include "sim/anim/graph.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::rpg {

namespace {

// Only a swing opened by an animation marker belongs to a graph state.
// A later beginSwing from gameplay has its own swing number.
struct GraphSwing {
    std::uint64_t entry;
    std::uint32_t swing;
};

// One screen pixel to the right is half a world unit along x and −y (§4.1); the depth axis is
// the screen's "into" direction on the ground, (1, 1)/√2.
constexpr glm::vec2 kAcrossPerPixel{0.5f, -0.5f};
const glm::vec2 kDepthAxis{0.70710678f, 0.70710678f};

} // namespace

void registerFactionRecords(data::Records& records) {
    records.registerType<FactionDef>("factions");
}

void registerCombatTypes() {
    scene::registerComponent<Faction>();
    scene::registerComponent<Hurtbox>();
    scene::registerComponent<Attacker>();
}

// --- factions ----------------------------------------------------------------------------------

std::optional<FactionTable> FactionTable::build(std::span<const FactionDef> defs,
                                                std::vector<std::string>* errors) {
    FactionTable t;
    bool ok = true;
    for (const FactionDef& d : defs) t.defs_.emplace(d.id, d);
    const auto relate = [&](const std::string& a, const std::string& b, Relation r) {
        // Friendly beats neutral when the two lists disagree.
        for (const auto& key : {std::pair{a, b}, std::pair{b, a}}) {
            auto [it, fresh] = t.pairs_.emplace(key, r);
            if (!fresh && r == Relation::Friendly) it->second = r;
        }
    };
    for (const FactionDef& d : defs) {
        for (const auto& [list, rel] :
             {std::pair{&d.allies, Relation::Friendly}, std::pair{&d.neutral, Relation::Neutral}}) {
            for (const std::string& other : splitList(*list)) {
                if (!t.defs_.contains(other)) {
                    ok = false;
                    if (errors != nullptr)
                        errors->push_back(d.id + ": " + other + " is not a faction");
                    continue;
                }
                relate(d.id, other, rel);
            }
        }
    }
    if (!ok) return std::nullopt;
    return t;
}

std::optional<FactionTable> FactionTable::fromRecords(const data::Records& records,
                                                      std::vector<std::string>* errors) {
    std::vector<FactionDef> defs;
    for (const std::string& id : records.ids<FactionDef>())
        defs.push_back(*records.find<FactionDef>(id));
    return build(defs, errors);
}

Relation FactionTable::relation(std::string_view a, std::string_view b) const {
    if (a == b && !a.empty()) return Relation::Friendly;
    const auto it = pairs_.find({std::string(a), std::string(b)});
    return it == pairs_.end() ? Relation::Hostile : it->second;
}

// --- hitboxes ----------------------------------------------------------------------------------

void beginSwing(Attacker& attacker) {
    attacker.swinging = true;
    ++attacker.swing;
    attacker.hit.clear();
}

void endSwing(Attacker& attacker) {
    attacker.swinging = false;
}

std::vector<WorldHitbox> hitboxesOf(const anim::Frame& frame, bool flip, glm::vec3 foot,
                                    float depth) {
    std::vector<WorldHitbox> out;
    const glm::vec2 depthHalf = kDepthAxis * (depth * 0.5f);
    for (const anim::SliceRect& s : frame.slices) {
        if (!s.name.starts_with("hit:")) continue;
        // Columns [x0, x1) and rows [y0, y1) in frame pixels; the pivot texel's centre is the
        // foot point.
        float x0 = static_cast<float>(s.rect.x);
        float x1 = x0 + static_cast<float>(s.rect.z);
        if (flip) {
            const auto w = static_cast<float>(frame.size.x);
            x0 = w - x1;
            x1 = w - static_cast<float>(s.rect.x);
        }
        // The pivot mirrors with the frame (as the Animator draws it).
        const int pivotX = flip ? frame.size.x - 1 - frame.pivot.x : frame.pivot.x;
        const float px = static_cast<float>(pivotX) + 0.5f;
        const float py = static_cast<float>(frame.pivot.y) + 1.0f; // the foot row's bottom edge
        const glm::vec2 a = glm::vec2(foot) + kAcrossPerPixel * (x0 - px);
        const glm::vec2 b = glm::vec2(foot) + kAcrossPerPixel * (x1 - px);
        WorldHitbox box;
        box.name = s.name;
        box.corners = {a - depthHalf, b - depthHalf, b + depthHalf, a + depthHalf};
        box.zMin = foot.z + (py - static_cast<float>(s.rect.y + s.rect.w));
        box.zMax = foot.z + (py - static_cast<float>(s.rect.y));
        const glm::vec2 c = (a + b) * 0.5f;
        box.centre = {c.x, c.y, (box.zMin + box.zMax) * 0.5f};
        out.push_back(std::move(box));
    }
    return out;
}

HitboxSystem::HitboxSystem(scene::Scene& scene, std::shared_ptr<const FactionTable> factions)
    : scene_(&scene), factions_(std::move(factions)) {
    registerCombatTypes();
    scene.events().sink<anim::AnimationEvent>().connect<&HitboxSystem::onAnimationEvent>(*this);
    scene.systems().add(scene::Phase::Combat, "hitboxes", [this](scene::SystemContext& ctx) {
        const assets::AssetManager* assets = ctx.scene.assets();
        if (assets == nullptr) return;
        auto& reg = ctx.registry;
        auto view = reg.view<Attacker, anim::Animator, scene::Transform>();
        for (const auto [e, attacker, a, t] : view.each()) {
            if (!attacker.swinging) continue;
            if (const auto* owner = reg.try_get<GraphSwing>(e)) {
                const auto* graph = reg.try_get<anim::GraphPlayer>(e);
                if (owner->swing == attacker.swing &&
                    (!graph || graph->entries() != owner->entry)) {
                    endSwing(attacker);
                    reg.remove<GraphSwing>(e);
                    continue;
                }
            }
            if (assets->state(a.sheet) != assets::AssetState::Ready) continue;
            const auto& sheet = assets->get<anim::SpriteSheet>(a.sheet);
            const int frame = anim::currentFrame(a, sheet);
            if (frame < 0) continue;
            const std::string* mine = nullptr;
            if (const auto* f = reg.try_get<Faction>(e)) mine = &f->id;
            for (const WorldHitbox& box : hitboxesOf(sheet.frames[static_cast<std::size_t>(frame)],
                                                     a.flip, {t.x, t.y, t.z}, attacker.depth)) {
                for (const std::uint32_t id :
                     ctx.scene.physics().overlapPolygon(box.corners, box.zMin, box.zMax)) {
                    const auto target = static_cast<entt::entity>(id);
                    if (target == e || !reg.valid(target)) continue;
                    const auto* hurt = reg.try_get<Hurtbox>(target);
                    if (hurt == nullptr || !hurt->enabled) continue;
                    if (std::find(attacker.hit.begin(), attacker.hit.end(), target) !=
                        attacker.hit.end()) {
                        continue;
                    }
                    if (!attacker.friendlyFire && !temporarilyHostile(reg, e, target)) {
                        const auto* theirs = reg.try_get<Faction>(target);
                        const Relation r = factions_->relation(mine != nullptr ? *mine : "",
                                                               theirs != nullptr ? theirs->id : "");
                        if (r != Relation::Hostile) continue;
                    }
                    attacker.hit.push_back(target);
                    ctx.events.enqueue(Hit{.attacker = e,
                                           .target = target,
                                           .swing = attacker.swing,
                                           .hitbox = box.name,
                                           .point = box.centre,
                                           .power = attacker.power,
                                           .element = attacker.element,
                                           .status = attacker.status});
                }
            }
        }
    });
}

HitboxSystem::~HitboxSystem() {
    scene_->events().sink<anim::AnimationEvent>().disconnect<&HitboxSystem::onAnimationEvent>(
        *this);
    scene_->systems().remove("hitboxes");
}

void HitboxSystem::onAnimationEvent(const anim::AnimationEvent& event) {
    auto& reg = scene_->registry();
    if (!reg.valid(event.entity)) return;
    auto* attacker = reg.try_get<Attacker>(event.entity);
    if (attacker == nullptr) return;
    if (event.name == "hitbox:on") {
        beginSwing(*attacker);
        if (const auto* graph = reg.try_get<anim::GraphPlayer>(event.entity)) {
            reg.emplace_or_replace<GraphSwing>(event.entity,
                                               GraphSwing{graph->entries(), attacker->swing});
        }
    }
    if (event.name == "hitbox:off") {
        endSwing(*attacker);
        reg.remove<GraphSwing>(event.entity);
    }
}

} // namespace obskur::rpg
