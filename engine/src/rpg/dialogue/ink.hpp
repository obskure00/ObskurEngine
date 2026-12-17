#pragma once

// Ink dialogue (ARCHITECTURE.md §15.8, D18, roadmap M14.1), run by inkcpp.
//
// - InkStory: a story compiled once from inklecate's .ink.json (inkcpp compiles that JSON into
//   its binary format in memory) and shared by every runner of it. It also knows the story's
//   global variables, read from the JSON's "global decl".
// - InkRunner: one playthrough with its own variables: lines with their tags, choices with
//   theirs, jumps to knots, external functions and the world-state binding.
// - World-state binding: an Ink global variable is the world-state key of the same name, with
//   `__` standing for `.` (Ink names cannot have dots): `quest__stage` is `quest.stage`. On
//   binding, keys the world already has are copied into Ink; from then on a change on either side
//   is copied to the other.
// - Tags are plain strings; "speaker:mira" splits into key and value, "auto" has an empty value.

#include "rpg/state/world_state.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace obskur::rpg {

// An Ink value as the engine sees it: the world state's value types.
using InkValue = StateValue;

struct InkLine {
    std::string text; // without the line break
    std::vector<std::string> tags;
};

struct InkChoice {
    std::string text;
    std::vector<std::string> tags;
};

// "speaker:mira" → ("speaker", "mira"); "auto" → ("auto", ""). Whitespace around either is
// dropped.
std::pair<std::string_view, std::string_view> splitTag(std::string_view tag);
// The value of the first tag with this key, if any.
std::optional<std::string> tagValue(std::span<const std::string> tags, std::string_view key);

// `quest__stage` ↔ `quest.stage`.
std::string inkNameToKey(std::string_view name);
std::string keyToInkName(std::string_view key);

class InkStory {
public:
    // Compiles a .ink.json document; null with *error when it is not one inkcpp can run.
    static std::shared_ptr<InkStory> fromJson(std::string_view json, std::string* error = nullptr);
    ~InkStory();
    InkStory(const InkStory&) = delete;
    InkStory& operator=(const InkStory&) = delete;

    // The global variables (VAR) the story declares, in declaration order.
    const std::vector<std::string>& variables() const { return variables_; }
    // The external functions (EXTERNAL) it declares.
    const std::vector<std::string>& externals() const { return externals_; }

private:
    InkStory() = default;
    friend class InkRunner;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::vector<std::string> variables_;
    std::vector<std::string> externals_;
};

class InkRunner {
public:
    explicit InkRunner(std::shared_ptr<InkStory> story);
    ~InkRunner();
    InkRunner(const InkRunner&) = delete;
    InkRunner& operator=(const InkRunner&) = delete;

    const InkStory& story() const { return *story_; }

    // Whether there is another line before the next choice or the end.
    bool canContinue() const;
    // The next line; an empty line when there is none. Runtime errors in the story (an external
    // function nobody bound, for one) end the story and are kept in error().
    InkLine next();
    // The choices offered once the lines run out.
    std::vector<InkChoice> choices() const;
    // Takes a choice; false for an index out of range.
    bool choose(std::size_t index);
    // Neither lines nor choices left.
    bool done() const { return !canContinue() && choices().empty(); }
    // Continues from a knot or stitch ("town" or "town.mira"); false when there is none.
    bool jump(std::string_view path);
    // The last runtime error, if one stopped the story.
    const std::string& error() const { return error_; }

    // Global variables; nullopt (or false) for names the story does not declare, and for
    // values of another type than the variable's (numbers convert between int and float).
    std::optional<InkValue> get(std::string_view name) const;
    bool set(std::string_view name, const InkValue& value);
    // Called after a global variable changes, by the story or by set().
    std::function<void(std::string_view name, const InkValue& value)> onVariableChanged;

    // An external function: it gets the call's arguments and returns its result (nullopt: none).
    // Bind every EXTERNAL the story calls before running into it.
    using ExternalFunction = std::function<std::optional<InkValue>(std::span<const InkValue>)>;
    void bind(std::string_view name, ExternalFunction function);

    // Binds the story's globals to the world state, both ways (see the top of this file), until
    // unbindWorldState() or the runner's end. The world must outlive the binding.
    void bindWorldState(WorldState& world);
    void unbindWorldState();

private:
    struct Impl;
    std::shared_ptr<InkStory> story_;
    std::unique_ptr<Impl> impl_;
    std::string error_;
    WorldState* world_ = nullptr;
    std::uint64_t worldListener_ = 0;
    bool syncing_ = false; // a change being copied, so its echo is not copied back
};

} // namespace obskur::rpg
