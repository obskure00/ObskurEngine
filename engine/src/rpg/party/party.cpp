#include "rpg/party/party.hpp"

#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/steering.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>

namespace obskur::rpg {

void registerPartyTypes() {
    scene::registerComponent<PartyMember>();
}

bool Party::contains(entt::entity e) const {
    return std::find(members_.begin(), members_.end(), e) != members_.end();
}

bool Party::join(entt::entity e) {
    auto& reg = scene_.registry();
    if (!reg.valid(e) || contains(e)) return false;
    if (!reg.all_of<PartyMember>(e)) reg.emplace<PartyMember>(e);
    members_.push_back(e);
    const entt::entity previous = leader_;
    if (leader_ == entt::null || !reg.valid(leader_)) leader_ = e;
    applyRoles(previous);
    scene_.events().enqueue(PartyChanged{e, true});
    return true;
}

bool Party::leave(entt::entity e) {
    const auto it = std::find(members_.begin(), members_.end(), e);
    if (it == members_.end()) return false;
    const std::size_t index = static_cast<std::size_t>(it - members_.begin());
    members_.erase(it);
    auto& reg = scene_.registry();
    if (reg.valid(e)) {
        reg.remove<PlayerController, Follower, Brain>(e);
        if (auto* m = reg.try_get<NavMover>(e)) clearPath(*m);
    }
    const entt::entity previous = leader_;
    if (leader_ == e) {
        leader_ = members_.empty() ? entt::null : members_[index % members_.size()];
        if (leader_ != entt::null) scene_.events().enqueue(LeaderChanged{e, leader_});
    }
    applyRoles(previous == e ? entt::null : previous);
    scene_.events().enqueue(PartyChanged{e, false});
    return true;
}

bool Party::setLeader(entt::entity e) {
    if (!contains(e) || !scene_.registry().valid(e)) return false;
    if (e == leader_) return true;
    const entt::entity previous = leader_;
    leader_ = e;
    applyRoles(previous);
    scene_.events().enqueue(LeaderChanged{previous, e});
    return true;
}

entt::entity Party::cycle(int dir) {
    if (members_.empty()) return entt::null;
    const auto it = std::find(members_.begin(), members_.end(), leader_);
    const auto n = static_cast<std::ptrdiff_t>(members_.size());
    const std::ptrdiff_t at = it == members_.end() ? 0 : it - members_.begin();
    const std::ptrdiff_t next = ((at + (dir < 0 ? -1 : 1)) % n + n) % n;
    setLeader(members_[static_cast<std::size_t>(next)]);
    return leader_;
}

void Party::refresh() {
    applyRoles(entt::null);
}

void Party::applyRoles(entt::entity previous) {
    auto& reg = scene_.registry();
    std::erase_if(members_, [&](entt::entity m) { return !reg.valid(m); });
    if (leader_ != entt::null && !reg.valid(leader_)) {
        leader_ = members_.empty() ? entt::null : members_.front();
    }
    if (leader_ == entt::null) return;

    // The leader: control (the previous leader's tuning) and the camera.
    PlayerController control;
    if (previous != entt::null && reg.valid(previous)) {
        if (const auto* pc = reg.try_get<PlayerController>(previous)) {
            control.speed = pc->speed;
            control.jumpSpeed = pc->jumpSpeed;
            control.jumpBuffer = pc->jumpBuffer;
            control.coyoteTime = pc->coyoteTime;
        }
    }
    if (!reg.all_of<PlayerController>(leader_)) reg.emplace<PlayerController>(leader_, control);
    // The controller moves the leader: no follower, brain or path steering on it.
    reg.remove<Follower, Brain, NavMover>(leader_);
    const auto target = scene_.camera().target();
    if (!target || *target == previous || !reg.valid(*target) || contains(*target)) {
        if (!target || *target != leader_) scene_.follow(leader_, scene_.camera().desc());
    }

    // The others follow and fight.
    for (const entt::entity m : members_) {
        if (m == leader_) continue;
        reg.remove<PlayerController>(m);
        if (auto* body = reg.try_get<physics::Body>(m)) body->velocity = {0.0f, 0.0f};
        const PartyMember& member = reg.get<PartyMember>(m);
        Follower f;
        if (const auto* old = reg.try_get<Follower>(m)) f = *old;
        if (f.leader != leader_) {
            f.crumbs.clear();
            f.hasLast = false;
        }
        f.leader = leader_;
        f.spacing = member.spacing;
        reg.emplace_or_replace<Follower>(m, f);
        if (!reg.all_of<NavMover>(m)) reg.emplace<NavMover>(m);
        if (!member.brain.empty()) {
            const auto* brain = reg.try_get<Brain>(m);
            if (brain == nullptr || brain->def != member.brain) {
                Brain b;
                b.def = member.brain;
                reg.emplace_or_replace<Brain>(m, b);
            }
        }
    }
}

} // namespace obskur::rpg
