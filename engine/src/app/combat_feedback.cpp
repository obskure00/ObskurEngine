#include "app/engine.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"

namespace obskur {

void Engine::attachCombatFeedback() {
    newIntents_.clear();
    impact_ = critical_ = focusHit_ = heavyHit_ = false;
    scene_->events().sink<rpg::Damaged>().connect<&Engine::onImpact>(*this);
    auto& reg = scene_->registry();
    reg.on_construct<rpg::AttackIntent>().connect<&Engine::onIntent>(*this);
    reg.on_update<rpg::AttackIntent>().connect<&Engine::onIntent>(*this);
    // A replacement scene may already contain a wind-up.
    for (auto e : reg.view<rpg::AttackIntent>()) newIntents_.push_back(e);
}

void Engine::onIntent(entt::registry&, entt::entity actor) {
    newIntents_.push_back(actor);
}

void Engine::onImpact(const rpg::Damaged& hit) {
    impact_ = true;
    critical_ |= hit.critical;
    if (scene_->camera().target() == hit.target) {
        focusHit_ = true;
        heavyHit_ |= hit.critical;
    }
}

// Once per simulation tick. Simultaneous strikes share each layer. Read the
// committed action after cancellation checks, before a second tick can advance it.
void Engine::playCombatFeedback() {
    const auto& reg = scene_->registry();
    bool melee = false, ranged = false, area = false;
    for (auto e : newIntents_) {
        if (!reg.valid(e) || !reg.all_of<rpg::AttackIntent, rpg::Abilities>(e)) continue;
        const auto phase = reg.get<rpg::Abilities>(e).phase;
        if (phase != rpg::AbilityPhase::Startup && phase != rpg::AbilityPhase::Active) continue;
        const auto& intent = reg.get<rpg::AttackIntent>(e);
        melee |= intent.melee;
        ranged |= intent.projectile;
        area |= intent.area;
    }
    newIntents_.clear();
    // Native projects may run without the engine asset mount. Do not cache
    // missing cues as failed loads before a later mount makes them available.
    const auto sound = [this](std::string_view path) {
        if (!uiSounds_.contains(path) && !assets_->vfs().exists(path)) return false;
        playSound(path, scene::AudioBus::Sfx);
        return true;
    };
    if (melee) sound("combat/sweep.wav");
    if (ranged) sound("combat/bow.wav");
    if (area) sound("combat/pulse.wav");
    if (settings_.impactSounds) {
        // One contact cue per tick. Being hit wins a trade, even in a crowd.
        if (impact_ && !(focusHit_ && sound("combat/hurt.wav"))) sound("combat/impact.wav");
        if (critical_) sound("combat/ring.wav");
    }
    if (settings_.vibration && focusHit_) rumble_.pulse(heavyHit_, options_.hidden);
    impact_ = critical_ = focusHit_ = heavyHit_ = false;
}

} // namespace obskur
