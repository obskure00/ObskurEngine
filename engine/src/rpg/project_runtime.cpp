#include "rpg/project_runtime.hpp"

namespace obskur::rpg {
std::optional<ProjectRuntime> ProjectRuntime::build(const ProjectSystems& systems,
                                                    const data::Records& records,
                                                    std::string& error) {
    if (auto why = systems.problem()) {
        error = *why;
        return std::nullopt;
    }
    ProjectRuntime runtime;
    if (!systems.stats) return runtime;
    std::vector<std::string> issues;
    auto sheet = StatSheet::fromRecords(records, &issues);
    if (!sheet || !sheet->size()) {
        error = "systems.stats: ";
        error += issues.empty() ? "requires at least one stat in data/stats" : issues.front();
        return std::nullopt;
    }
    runtime.stats = std::make_shared<StatSheet>(std::move(*sheet));
    if (systems.statuses) {
        auto lib = StatusLibrary::fromRecords(records, *runtime.stats, &issues);
        if (!lib) {
            error = "systems.statuses: ";
            error += issues.empty() ? "invalid status library" : issues.front();
            return std::nullopt;
        }
        runtime.statuses = std::make_shared<StatusLibrary>(std::move(*lib));
    }
    return runtime;
}
} // namespace obskur::rpg
