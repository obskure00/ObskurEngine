#include "sim/scene/scheduler.hpp"

#include <algorithm>

namespace obskur::scene {

std::string_view phaseName(Phase phase) {
    switch (phase) {
    case Phase::Input:
        return "input";
    case Phase::Script:
        return "script";
    case Phase::Ai:
        return "ai";
    case Phase::Gameplay:
        return "gameplay";
    case Phase::Physics:
        return "physics";
    case Phase::PostPhysics:
        return "postPhysics";
    case Phase::Combat:
        return "combat";
    case Phase::Animation:
        return "animation";
    case Phase::Fx:
        return "fx";
    case Phase::Camera:
        return "camera";
    case Phase::Ui:
        return "ui";
    case Phase::Audio:
        return "audio";
    }
    return "?";
}

void Scheduler::add(Phase phase, std::string name, SystemFn fn) {
    if (running_) {
        pendingAdds_.push_back({phase, {std::move(name), std::move(fn)}});
        return;
    }
    phases_[static_cast<std::size_t>(phase)].push_back({std::move(name), std::move(fn)});
}

std::size_t Scheduler::remove(std::string_view name) {
    if (running_) {
        pendingRemovals_.emplace_back(name);
        return 0;
    }
    std::size_t removed = 0;
    for (auto& systems : phases_) {
        removed += static_cast<std::size_t>(
            std::erase_if(systems, [name](const Entry& e) { return e.name == name; }));
    }
    return removed;
}

void Scheduler::clear() {
    for (auto& systems : phases_) systems.clear();
}

void Scheduler::runPhase(Phase phase, SystemContext& ctx) {
    ctx.phase = phase;
    running_ = true;
    for (Entry& entry : phases_[static_cast<std::size_t>(phase)]) entry.fn(ctx);
    running_ = false;
    // Changes made by systems while the phase ran take effect now, in the order they were made.
    if (!pendingRemovals_.empty() || !pendingAdds_.empty()) {
        for (const std::string& name : pendingRemovals_) remove(name);
        for (auto& [p, entry] : pendingAdds_) {
            phases_[static_cast<std::size_t>(p)].push_back(std::move(entry));
        }
        pendingRemovals_.clear();
        pendingAdds_.clear();
    }
}

std::size_t Scheduler::size() const {
    std::size_t total = 0;
    for (const auto& systems : phases_) total += systems.size();
    return total;
}

std::vector<std::string_view> Scheduler::names(Phase phase) const {
    std::vector<std::string_view> result;
    for (const Entry& e : phases_[static_cast<std::size_t>(phase)]) result.push_back(e.name);
    return result;
}

} // namespace obskur::scene
