#pragma once

// The frame pipeline as a list of pass objects (ARCHITECTURE.md §9.5, roadmap M5.1): a minimal
// render graph. Each pass names the targets it reads and writes; the pipeline runs the enabled
// passes in order and checks that every input is written by an earlier enabled pass or is an
// external target (the engine's own, such as the low-resolution output). Games insert, replace
// or disable passes by name; a disabled pass costs nothing.

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::render {

class Pass {
public:
    Pass(std::string name, std::vector<std::string> inputs, std::vector<std::string> outputs)
        : name_(std::move(name)), inputs_(std::move(inputs)), outputs_(std::move(outputs)) {}
    virtual ~Pass() = default;
    Pass(const Pass&) = delete;
    Pass& operator=(const Pass&) = delete;

    const std::string& name() const { return name_; }
    const std::vector<std::string>& inputs() const { return inputs_; }
    const std::vector<std::string>& outputs() const { return outputs_; }
    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled) { enabled_ = enabled; }

    virtual void execute() = 0;

private:
    std::string name_;
    std::vector<std::string> inputs_;
    std::vector<std::string> outputs_;
    bool enabled_ = true;
};

// A pass whose work is a function: what the engine's own passes are.
class FunctionPass final : public Pass {
public:
    FunctionPass(std::string name, std::vector<std::string> inputs,
                 std::vector<std::string> outputs, std::function<void()> run)
        : Pass(std::move(name), std::move(inputs), std::move(outputs)), run_(std::move(run)) {}
    void execute() override {
        if (run_) run_();
    }

private:
    std::function<void()> run_;
};

class Pipeline {
public:
    // Targets that exist before the first pass (inputs no pass writes).
    void setExternal(std::vector<std::string> names) { external_ = std::move(names); }

    // Appends a pass, or puts it before or after the named one (appended when there is none).
    Pass& add(std::unique_ptr<Pass> pass);
    Pass& insertBefore(std::string_view before, std::unique_ptr<Pass> pass);
    Pass& insertAfter(std::string_view after, std::unique_ptr<Pass> pass);
    // Swaps the named pass for another; false when there is no such pass.
    bool replace(std::string_view name, std::unique_ptr<Pass> pass);
    bool remove(std::string_view name);
    // False when there is no such pass.
    bool setEnabled(std::string_view name, bool enabled);

    Pass* find(std::string_view name);
    const std::vector<std::unique_ptr<Pass>>& passes() const { return passes_; }

    // Empty when every enabled pass's inputs are external or written by an earlier enabled pass;
    // otherwise the first problem, such as "composite reads L, which no earlier pass writes".
    std::string validate() const;

    // Runs the enabled passes in order. Returns validate()'s message without running anything
    // when the list is inconsistent. around, when set, is called with each enabled pass's index
    // in passes() before (true) and after (false) it runs: the engine times passes with it.
    std::string execute(const std::function<void(std::size_t, bool)>& around = {});

private:
    std::vector<std::unique_ptr<Pass>>::iterator position(std::string_view name);

    std::vector<std::unique_ptr<Pass>> passes_;
    std::vector<std::string> external_;
};

} // namespace obskur::render
