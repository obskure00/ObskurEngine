#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <entt/entity/fwd.hpp>
#include <entt/signal/fwd.hpp>

namespace obskur {
class Rng;
}
namespace obskur::input {
class Input;
}

namespace obskur::scene {

class Scene;

// The fixed-step phases, run in this order every step (ARCHITECTURE.md §7.3).
enum class Phase : std::uint8_t {
    Input,
    Script,
    Ai,
    Gameplay,
    Physics,
    PostPhysics,
    Combat,
    Animation,
    Fx,
    Camera,
    Ui,
    Audio,
};
inline constexpr std::size_t kPhaseCount = 12;

std::string_view phaseName(Phase phase);

// What a system sees (§7.2). Physics and assets join as their milestones arrive.
struct SystemContext {
    Scene& scene;
    entt::registry& registry;
    entt::dispatcher& events;
    Rng& rng;
    const input::Input& input; // actions and axes latched for this step (§7.6)
    float dt = 0.0f;         // the fixed step in seconds
    std::uint64_t step = 0;  // index of the step being run, from 0
    Phase phase = Phase::Input;
};

using SystemFn = std::function<void(SystemContext&)>;

// Systems by phase. Within a phase they run in registration order (§7.3).
class Scheduler {
public:
    // Adds a system to a phase. Names are for debugging and remove(); they need not be unique.
    // Called from a running system, the change waits until that phase has finished.
    void add(Phase phase, std::string name, SystemFn fn);
    // Removes every system with this name. Returns how many were removed (0 when called from a
    // running system: the removal waits until that phase has finished).
    std::size_t remove(std::string_view name);
    void clear();

    // Runs one phase's systems in order.
    void runPhase(Phase phase, SystemContext& ctx);

    std::size_t size() const;
    // The names in a phase, in run order.
    std::vector<std::string_view> names(Phase phase) const;

    // Wall-clock time of the last run of a phase and of each of its systems, in milliseconds
    // (the editor's Profiler panel, §17, M10.3). Measuring never changes what the systems do.
    double phaseMilliseconds(Phase phase) const {
        return phaseMs_[static_cast<std::size_t>(phase)];
    }
    struct SystemTiming {
        std::string_view name;
        double milliseconds = 0.0;
    };
    std::vector<SystemTiming> systemTimings(Phase phase) const;

private:
    struct Entry {
        std::string name;
        SystemFn fn;
        double lastMs = 0.0;
    };
    std::array<double, kPhaseCount> phaseMs_{};
    std::array<std::vector<Entry>, kPhaseCount> phases_;
    bool running_ = false;
    std::vector<std::pair<Phase, Entry>> pendingAdds_;
    std::vector<std::string> pendingRemovals_;
};

} // namespace obskur::scene
