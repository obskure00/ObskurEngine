#include "sim/scene/scheduler.hpp"
#include "core/profile.hpp"

#include <algorithm>
#include <chrono>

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
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::duration d) {
        return std::chrono::duration<double, std::milli>(d).count();
    };
    const Clock::time_point start = Clock::now();
    Clock::time_point last = start;
    for (Entry& entry : phases_[static_cast<std::size_t>(phase)]) {
        OBSKUR_NAMED_ZONE(systemZone, entry.name.c_str());
        entry.fn(ctx);
        const Clock::time_point now = Clock::now();
        entry.lastMs = ms(now - last);
        last = now;
    }
    phaseMs_[static_cast<std::size_t>(phase)] = ms(last - start);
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

std::vector<Scheduler::SystemTiming> Scheduler::systemTimings(Phase phase) const {
    std::vector<SystemTiming> out;
    for (const Entry& e : phases_[static_cast<std::size_t>(phase)]) {
        out.push_back({e.name, e.lastMs});
    }
    return out;
}

} // namespace obskur::scene
