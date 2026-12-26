#include "rpg/dialogue/ink.hpp"

#include "core/log.hpp"

#include <choice.h>
#include <compiler.h>
#include <globals.h>
#include <runner.h>
#include <story.h>
#include <types.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <type_traits>
#include <variant>

namespace obskur::rpg {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\n' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

// The VAR names under "global decl" and every EXTERNAL called ("x()") anywhere in the story.
void scanStory(const nlohmann::json& node, std::vector<std::string>& externals,
               std::set<std::string>& seen) {
    if (node.is_object()) {
        if (const auto it = node.find("x()"); it != node.end() && it->is_string()) {
            const std::string name = it->get<std::string>();
            if (seen.insert(name).second) externals.push_back(name);
        }
        for (const auto& [key, child] : node.items()) scanStory(child, externals, seen);
    } else if (node.is_array()) {
        for (const auto& child : node) scanStory(child, externals, seen);
    }
}

std::optional<InkValue> fromInk(const ink::runtime::value& v) {
    using T = ink::runtime::value::Type;
    switch (v.type) {
    case T::Bool:
        return InkValue{v.get<T::Bool>()};
    case T::Uint32:
        return InkValue{static_cast<std::int64_t>(v.get<T::Uint32>())};
    case T::Int32:
        return InkValue{static_cast<std::int64_t>(v.get<T::Int32>())};
    case T::String:
        return InkValue{std::string(v.get<T::String>())};
    case T::Float:
        return InkValue{static_cast<double>(v.get<T::Float>())};
    default:
        return std::nullopt; // lists are not mirrored
    }
}

std::int32_t clampInt(std::int64_t v) {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(
        v, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max()));
}

// A value for an Ink variable of type `as` (the variable keeps its type); the string must live
// until the call that takes it returns. nullopt when it does not convert.
std::optional<ink::runtime::value> toInk(const InkValue& v, ink::runtime::value::Type as) {
    using T = ink::runtime::value::Type;
    return std::visit(
        [as](const auto& x) -> std::optional<ink::runtime::value> {
            using X = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<X, std::string>) {
                if (as != T::String) return std::nullopt;
                return ink::runtime::value(x.c_str());
            } else {
                double n = 0.0;
                if constexpr (std::is_same_v<X, bool>) {
                    n = x ? 1.0 : 0.0;
                } else {
                    n = static_cast<double>(x);
                }
                switch (as) {
                case T::Bool:
                    return ink::runtime::value(n != 0.0);
                case T::Int32:
                    return ink::runtime::value(clampInt(static_cast<std::int64_t>(std::trunc(n))));
                case T::Uint32:
                    return ink::runtime::value(
                        static_cast<std::uint32_t>(std::max<std::int64_t>(0, std::llround(n))));
                case T::Float:
                    return ink::runtime::value(static_cast<float>(n));
                default:
                    return std::nullopt;
                }
            }
        },
        v);
}

// A value for an external function's result, whose type Ink does not fix.
ink::runtime::value toInkAny(const InkValue& v, std::set<std::string>& results) {
    return std::visit(
        [&results](const auto& x) -> ink::runtime::value {
            using X = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<X, std::string>) {
                // The runtime's generic value path borrows this pointer. Multiple
                // results can remain live together, including across lines.
                return ink::runtime::value(results.insert(x).first->c_str());
            } else if constexpr (std::is_same_v<X, bool>) {
                return ink::runtime::value(x);
            } else if constexpr (std::is_same_v<X, std::int64_t>) {
                return ink::runtime::value(clampInt(x));
            } else {
                return ink::runtime::value(static_cast<float>(x));
            }
        },
        v);
}

bool sameValue(const InkValue& a, const InkValue& b) {
    if (a.index() == b.index()) return a == b;
    // Ink floats are single precision: 1.5 from the world and 1.5f from Ink are the same.
    const auto number = [](const InkValue& v) -> std::optional<double> {
        if (const auto* i = std::get_if<std::int64_t>(&v)) return static_cast<double>(*i);
        if (const auto* d = std::get_if<double>(&v)) return *d;
        return std::nullopt;
    };
    const auto x = number(a);
    const auto y = number(b);
    return x && y && static_cast<float>(*x) == static_cast<float>(*y);
}

} // namespace

std::pair<std::string_view, std::string_view> splitTag(std::string_view tag) {
    tag = trim(tag);
    const std::size_t colon = tag.find(':');
    if (colon == std::string_view::npos) return {tag, {}};
    return {trim(tag.substr(0, colon)), trim(tag.substr(colon + 1))};
}

std::optional<std::string> tagValue(std::span<const std::string> tags, std::string_view key) {
    for (const std::string& t : tags) {
        const auto [k, v] = splitTag(t);
        if (k == key) return std::string(v);
    }
    return std::nullopt;
}

std::string inkNameToKey(std::string_view name) {
    std::string out;
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '_' && i + 1 < name.size() && name[i + 1] == '_') {
            out += '.';
            ++i;
        } else {
            out += name[i];
        }
    }
    return out;
}

std::string keyToInkName(std::string_view key) {
    std::string out;
    for (const char c : key) {
        if (c == '.') {
            out += "__";
        } else {
            out += c;
        }
    }
    return out;
}

// ---- InkStory -----------------------------------------------------------------------------

struct InkStory::Impl {
    std::unique_ptr<ink::runtime::story> story;
};

InkStory::~InkStory() = default;

std::shared_ptr<InkStory> InkStory::fromJson(std::string_view json, std::string* error) {
    const auto fail = [&](std::string message) -> std::shared_ptr<InkStory> {
        if (error != nullptr) *error = std::move(message);
        return nullptr;
    };
    if (json.starts_with("\xEF\xBB\xBF")) json.remove_prefix(3); // inklecate on Windows
    nlohmann::json doc = nlohmann::json::parse(json, nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("inkVersion")) {
        return fail("not an .ink.json document");
    }
    if (!doc.contains("root") || !doc.at("root").is_array() || doc.at("root").empty())
        return fail("ink: missing story root");
    std::shared_ptr<InkStory> out(new InkStory());
    if (const auto root = doc.find("root"); root != doc.end() && root->is_array()) {
        // The last element of the root container holds the named content, "global decl" too.
        const nlohmann::json& named = root->back();
        if (named.is_object()) {
            if (const auto decl = named.find("global decl"); decl != named.end()) {
                for (const auto& item : *decl) {
                    if (item.is_object()) {
                        if (const auto v = item.find("VAR="); v != item.end() && v->is_string()) {
                            out->variables_.push_back(v->get<std::string>());
                        }
                    }
                }
            }
        }
        std::set<std::string> seen;
        scanStory(*root, out->externals_, seen);
    }

    std::stringstream in{std::string(json)};
    std::stringstream binary;
    ink::compiler::compilation_results results;
    try {
        ink::compiler::run(in, binary, &results);
    } catch (const std::exception& e) {
        return fail(std::string("ink: ") + e.what());
    }
    if (!results.errors.empty()) return fail("ink: " + results.errors.front());
    const std::string bytes = binary.str();
    if (bytes.empty()) return fail("ink: the compiler wrote nothing");
    auto* data = new unsigned char[bytes.size()];
    std::memcpy(data, bytes.data(), bytes.size());
    out->impl_ = std::make_unique<Impl>();
    try {
        // The story frees data when it goes.
        out->impl_->story.reset(
            ink::runtime::story::from_binary(data, static_cast<ink::size_t>(bytes.size()), true));
    } catch (const std::exception& e) {
        return fail(std::string("ink: ") + e.what());
    }
    if (!out->impl_->story) return fail("ink: the compiled story did not load");
    return out;
}

// ---- InkRunner ----------------------------------------------------------------------------

struct InkRunner::Impl {
    // Stable addresses until the interpreter and globals have been destroyed.
    std::set<std::string> results;
    ink::runtime::globals globals;
    ink::runtime::runner runner;
    std::map<std::string, ExternalFunction, std::less<>> functions;
};

InkRunner::InkRunner(std::shared_ptr<InkStory> story)
    : story_(std::move(story)), impl_(std::make_unique<Impl>()) {
    ink::runtime::story& s = *story_->impl_->story;
    impl_->globals = s.new_globals();
    impl_->runner = s.new_runner(impl_->globals);
    for (const std::string& name : story_->variables_) {
        // Called with the new and old value; the first call, when observing starts, has no old
        // value and is skipped.
        impl_->globals->observe(
            name.c_str(),
            [this, name](ink::runtime::value now, ink::optional<ink::runtime::value> before) {
                if (!before.has_value()) return;
                const auto v = fromInk(now);
                if (!v) return;
                if (world_ != nullptr && !syncing_) {
                    syncing_ = true;
                    world_->set(inkNameToKey(name), *v);
                    syncing_ = false;
                }
                if (onVariableChanged) onVariableChanged(name, *v);
            });
    }
}

InkRunner::~InkRunner() {
    unbindWorldState();
}

bool InkRunner::canContinue() const {
    return error_.empty() && impl_->runner->can_continue();
}

InkLine InkRunner::next() {
    InkLine line;
    if (!canContinue()) return line;
    try {
        line.text = impl_->runner->getline();
        while (!line.text.empty() && (line.text.back() == '\n' || line.text.back() == '\r')) {
            line.text.pop_back();
        }
        for (ink::size_t i = 0; i < impl_->runner->num_tags(); ++i) {
            line.tags.emplace_back(impl_->runner->get_tag(i));
        }
    } catch (const std::exception& e) {
        error_ = e.what();
        log::warn("ink: {}", error_);
    }
    return line;
}

std::vector<InkChoice> InkRunner::choices() const {
    std::vector<InkChoice> out;
    if (!error_.empty()) return out;
    for (const ink::runtime::choice* c = impl_->runner->begin(); c != impl_->runner->end(); ++c) {
        InkChoice choice;
        choice.text = c->text();
        for (ink::size_t i = 0; i < c->num_tags(); ++i) choice.tags.emplace_back(c->get_tag(i));
        out.push_back(std::move(choice));
    }
    return out;
}

bool InkRunner::choose(std::size_t index) {
    if (!error_.empty() || index >= impl_->runner->num_choices()) return false;
    try {
        impl_->runner->choose(static_cast<ink::size_t>(index));
    } catch (const std::exception& e) {
        error_ = e.what();
        return false;
    }
    return true;
}

bool InkRunner::jump(std::string_view path) {
    if (path.empty()) return false;
    try {
        return impl_->runner->move_to(std::string(path).c_str());
    } catch (const std::exception& e) {
        error_ = e.what();
        return false;
    }
}

std::optional<InkValue> InkRunner::get(std::string_view name) const {
    const auto v = impl_->globals->get<ink::runtime::value>(std::string(name).c_str());
    if (!v) return std::nullopt;
    return fromInk(*v);
}

bool InkRunner::set(std::string_view name, const InkValue& value) {
    const std::string n(name);
    const auto current = impl_->globals->get<ink::runtime::value>(n.c_str());
    if (!current) return false;
    const auto v = toInk(value, current->type);
    if (!v) return false;
    return impl_->globals->set<ink::runtime::value>(n.c_str(), *v);
}

void InkRunner::bind(std::string_view name, ExternalFunction function) {
    const std::string n(name);
    impl_->functions[n] = std::move(function);
    impl_->runner->bind(
        n.c_str(),
        [this, n](std::size_t argc, const ink::runtime::value* argv) -> ink::runtime::value {
            std::vector<InkValue> args;
            args.reserve(argc);
            // inkcpp pops the arguments off its stack, so the last one comes first.
            for (std::size_t i = argc; i-- > 0;) {
                args.push_back(fromInk(argv[i]).value_or(InkValue{false}));
            }
            const auto it = impl_->functions.find(n);
            if (it == impl_->functions.end() || !it->second) {
                return ink::runtime::value(false);
            }
            const std::optional<InkValue> r = it->second(args);
            return r ? toInkAny(*r, impl_->results) : ink::runtime::value(false);
        });
}

void InkRunner::bindWorldState(WorldState& world) {
    unbindWorldState();
    world_ = &world;
    syncing_ = true;
    for (const std::string& name : story_->variables_) {
        if (const auto v = world.get(inkNameToKey(name))) set(name, *v);
    }
    syncing_ = false;
    worldListener_ = world.listen([this](const WorldStateChanged& change) {
        if (syncing_) return;
        const std::string name = keyToInkName(change.key);
        const auto& vars = story_->variables_;
        if (std::find(vars.begin(), vars.end(), name) == vars.end()) return;
        const auto now = get(name);
        if (now && sameValue(*now, change.after)) return;
        syncing_ = true;
        set(name, change.after);
        syncing_ = false;
    });
}

void InkRunner::unbindWorldState() {
    if (world_ != nullptr) world_->unlisten(worldListener_);
    world_ = nullptr;
    worldListener_ = 0;
}

} // namespace obskur::rpg
