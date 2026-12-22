#include "render/pipeline.hpp"
#include "gfx/profile.hpp"

#include <algorithm>

namespace obskur::render {

std::vector<std::unique_ptr<Pass>>::iterator Pipeline::position(std::string_view name) {
    return std::find_if(passes_.begin(), passes_.end(),
                        [&](const std::unique_ptr<Pass>& p) { return p->name() == name; });
}

Pass& Pipeline::add(std::unique_ptr<Pass> pass) {
    passes_.push_back(std::move(pass));
    return *passes_.back();
}

Pass& Pipeline::insertBefore(std::string_view before, std::unique_ptr<Pass> pass) {
    const auto it = passes_.insert(position(before), std::move(pass));
    return **it;
}

Pass& Pipeline::insertAfter(std::string_view after, std::unique_ptr<Pass> pass) {
    auto at = position(after);
    if (at != passes_.end()) ++at;
    const auto it = passes_.insert(at, std::move(pass));
    return **it;
}

bool Pipeline::replace(std::string_view name, std::unique_ptr<Pass> pass) {
    const auto it = position(name);
    if (it == passes_.end()) return false;
    *it = std::move(pass);
    return true;
}

bool Pipeline::remove(std::string_view name) {
    const auto it = position(name);
    if (it == passes_.end()) return false;
    passes_.erase(it);
    return true;
}

bool Pipeline::setEnabled(std::string_view name, bool enabled) {
    Pass* pass = find(name);
    if (pass == nullptr) return false;
    pass->setEnabled(enabled);
    return true;
}

Pass* Pipeline::find(std::string_view name) {
    const auto it = position(name);
    return it == passes_.end() ? nullptr : it->get();
}

std::string Pipeline::validate() const {
    std::vector<std::string> written = external_;
    const auto has = [&](const std::string& name) {
        return std::find(written.begin(), written.end(), name) != written.end();
    };
    for (const auto& pass : passes_) {
        if (!pass->enabled()) continue;
        for (const std::string& input : pass->inputs()) {
            if (!has(input)) {
                return pass->name() + " reads " + input + ", which no earlier pass writes";
            }
        }
        for (const std::string& output : pass->outputs()) {
            if (!has(output)) written.push_back(output);
        }
    }
    return {};
}

std::string Pipeline::execute(const std::function<void(std::size_t, bool)>& around) {
    std::string problem = validate();
    if (!problem.empty()) return problem;
    for (std::size_t i = 0; i < passes_.size(); ++i) {
        if (!passes_[i]->enabled()) continue;
        if (around) around(i, true);
        gfx::profilePass(passes_[i]->name().c_str(), [&] { passes_[i]->execute(); });
        if (around) around(i, false);
    }
    return {};
}

} // namespace obskur::render
