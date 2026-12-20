#include "rpg/stats/status.hpp"

#include "core/log.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>

namespace obskur::rpg {

namespace {

constexpr double kEpsilon = 1e-9; // tick and expiry tolerance for summed frame times

bool isSeparator(char c) {
    return c == ',' || std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool isNameChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.';
}

// "speed *1.5, attack +10%, def -2" → modifiers; error names the column.
bool parseModifiers(std::string_view text, const std::string& source, std::vector<Modifier>& out,
                    std::string& error) {
    std::size_t i = 0;
    const auto skip = [&] {
        while (i < text.size() && isSeparator(text[i])) ++i;
    };
    const auto spaces = [&] {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) ++i;
    };
    skip();
    while (i < text.size()) {
        const std::size_t start = i;
        while (i < text.size() && isNameChar(text[i])) ++i;
        if (i == start) {
            error = std::format("column {}: a stat name is missing", start + 1);
            return false;
        }
        Modifier m;
        m.stat = std::string(text.substr(start, i - start));
        m.source = source;
        spaces();
        const std::size_t opAt = i;
        char op = i < text.size() ? text[i] : '\0';
        if (op != '+' && op != '-' && op != '*') {
            error = std::format("column {}: {} needs +N, -N, +N% or *N", opAt + 1, m.stat);
            return false;
        }
        ++i;
        spaces();
        const std::size_t numAt = i;
        // Digits and one '.', read with strtod (Apple's libc++ has no floating from_chars).
        std::size_t numEnd = i;
        while (
            numEnd < text.size() &&
            (std::isdigit(static_cast<unsigned char>(text[numEnd])) != 0 || text[numEnd] == '.')) {
            ++numEnd;
        }
        const std::string digits(text.substr(i, numEnd - i));
        char* parsedEnd = nullptr;
        const double value = std::strtod(digits.c_str(), &parsedEnd);
        if (digits.empty() || parsedEnd != digits.c_str() + digits.size()) {
            error = std::format("column {}: a number is missing", numAt + 1);
            return false;
        }
        i = numEnd;
        const bool percent = i < text.size() && text[i] == '%';
        if (percent) ++i;
        if (op == '*') {
            if (percent) {
                error = std::format("column {}: *N takes no %", opAt + 1);
                return false;
            }
            m.kind = ModifierKind::Multiply;
            m.value = value;
        } else {
            const double signedValue = op == '-' ? -value : value;
            m.kind = percent ? ModifierKind::AddPercent : ModifierKind::Flat;
            m.value = percent ? signedValue / 100.0 : signedValue;
        }
        out.push_back(std::move(m));
        if (i < text.size() && !isSeparator(text[i])) {
            error = std::format("column {}: unexpected '{}'", i + 1, text[i]);
            return false;
        }
        skip();
    }
    return true;
}

bool contains(const std::vector<std::string>& list, std::string_view s) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

} // namespace

void registerStatusRecords(data::Records& records) {
    scene::registerEnum<Stacking>(
        "Stacking",
        {{"refresh", Stacking::Refresh}, {"stack", Stacking::Stack}, {"ignore", Stacking::Ignore}});
    records.registerType<StatusEffectDef>("statuses");
}

std::vector<std::string> splitList(std::string_view text) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && isSeparator(text[i])) ++i;
        const std::size_t start = i;
        while (i < text.size() && !isSeparator(text[i])) ++i;
        if (i > start) out.emplace_back(text.substr(start, i - start));
    }
    return out;
}

// --- StatusLibrary -----------------------------------------------------------------------------

std::optional<StatusLibrary> StatusLibrary::build(std::span<const StatusEffectDef> defs,
                                                  const StatSheet& sheet,
                                                  std::vector<std::string>* errors) {
    StatusLibrary lib;
    bool ok = true;
    const auto problem = [&](const std::string& id, std::string message) {
        ok = false;
        if (errors != nullptr) errors->push_back(id + ": " + message);
    };
    for (const StatusEffectDef& def : defs) {
        if (lib.effects_.contains(def.id)) {
            problem(def.id, "defined twice");
            continue;
        }
        Effect e;
        e.def = def;
        std::string error;
        if (!parseModifiers(def.modifiers, "status:" + def.id, e.modifiers, error)) {
            problem(def.id, "modifiers " + error);
        }
        for (const Modifier& m : e.modifiers) {
            if (sheet.index(m.stat) == StatSheet::kNone) {
                problem(def.id, "modifies " + m.stat + ", which is not a stat");
            }
        }
        if (!def.tickStat.empty()) {
            const std::size_t s = sheet.index(def.tickStat);
            if (s == StatSheet::kNone) {
                problem(def.id, "ticks " + def.tickStat + ", which is not a stat");
            } else if (!sheet.def(s).resource) {
                problem(def.id, "ticks " + def.tickStat + ", which is not a resource");
            }
            if (!(def.tickInterval > 0.0)) problem(def.id, "tickInterval must be above 0");
        }
        if (def.maxStacks < 1) problem(def.id, "maxStacks must be 1 or more");
        e.flags = splitList(def.flags);
        e.tags = splitList(def.tags);
        if (!contains(e.tags, def.id)) e.tags.insert(e.tags.begin(), def.id);
        e.immunities = splitList(def.immunities);
        lib.effects_.emplace(def.id, std::move(e));
    }
    if (!ok) return std::nullopt;
    return lib;
}

std::optional<StatusLibrary> StatusLibrary::fromRecords(const data::Records& records,
                                                        const StatSheet& sheet,
                                                        std::vector<std::string>* errors) {
    std::vector<StatusEffectDef> defs;
    for (const std::string& id : records.ids<StatusEffectDef>()) {
        defs.push_back(*records.find<StatusEffectDef>(id));
    }
    return build(defs, sheet, errors);
}

const StatusLibrary::Effect* StatusLibrary::find(std::string_view id) const {
    const auto it = effects_.find(id);
    return it == effects_.end() ? nullptr : &it->second;
}

// --- StatusEffects -----------------------------------------------------------------------------

const StatusEffects::Active* StatusEffects::find(std::string_view id) const {
    for (const Active& a : active_) {
        if (a.effect->def.id == id) return &a;
    }
    return nullptr;
}

bool StatusEffects::restoreActive(std::string_view id, int stacks, double remaining, double timer,
                                  std::uint64_t order) {
    const auto* effect = library_ ? library_->find(id) : nullptr;
    if (!effect || find(id) || (!active_.empty() && order <= active_.back().order)) return false;
    const auto& def = effect->def;
    const int limit = def.stacking == Stacking::Stack ? def.maxStacks : 1;
    if (stacks < 1 || stacks > limit || !std::isfinite(remaining) ||
        (remaining <= 0.0 && remaining != -1.0) || !std::isfinite(timer))
        return false;
    // tick() tolerates a small rounding deficit and subtracts a full interval.
    if (!def.tickStat.empty() && def.tickAmount != 0.0) {
        if (timer < -kEpsilon || timer >= def.tickInterval) return false;
    } else if (timer != 0.0) {
        return false;
    }
    active_.push_back({effect, stacks, remaining, timer, order});
    nextOrder_ = order == std::numeric_limits<std::uint64_t>::max() ? order : order + 1;
    return true;
}

bool StatusEffects::immuneTo(const StatusLibrary::Effect& e) const {
    for (const std::string& tag : e.tags) {
        if (contains(immunities_, tag)) return true;
        for (const Active& a : active_) {
            if (contains(a.effect->immunities, tag)) return true;
        }
    }
    return false;
}

bool StatusEffects::isImmune(std::string_view id) const {
    const StatusLibrary::Effect* e = library_ ? library_->find(id) : nullptr;
    return e != nullptr && immuneTo(*e);
}

void StatusEffects::addModifiers(StatBlock& stats, const StatusLibrary::Effect& e) {
    for (const Modifier& m : e.modifiers) stats.addModifier(m);
}

void StatusEffects::removeAt(StatBlock& stats, std::size_t i) {
    stats.removeSource("status:" + active_[i].effect->def.id);
    active_.erase(active_.begin() + static_cast<std::ptrdiff_t>(i));
}

ApplyResult StatusEffects::apply(StatBlock& stats, std::string_view id) {
    const StatusLibrary::Effect* e = library_ ? library_->find(id) : nullptr;
    if (e == nullptr) {
        log::warn("status: no effect {}", id);
        return ApplyResult::Unknown;
    }
    if (immuneTo(*e)) return ApplyResult::Immune;
    const double duration = e->def.duration > 0.0 ? e->def.duration : -1.0;
    for (Active& a : active_) {
        if (a.effect != e) continue;
        switch (e->def.stacking) {
        case Stacking::Ignore:
            return ApplyResult::Ignored;
        case Stacking::Refresh:
            a.remaining = duration;
            return ApplyResult::Refreshed;
        case Stacking::Stack:
            a.remaining = duration;
            if (a.stacks >= e->def.maxStacks) return ApplyResult::Refreshed;
            ++a.stacks;
            addModifiers(stats, *e);
            return ApplyResult::Stacked;
        }
    }
    // A new effect's immunities clear what they now block.
    for (const std::string& tag : e->immunities) removeTagged(stats, tag);
    if (nextOrder_ == std::numeric_limits<std::uint64_t>::max()) {
        // Only relative order matters. Reclaim gaps before assigning another order.
        nextOrder_ = 0;
        for (auto& active : active_) active.order = nextOrder_++;
    }
    active_.push_back(Active{
        .effect = e, .stacks = 1, .remaining = duration, .tickTimer = 0.0, .order = nextOrder_++});
    addModifiers(stats, *e);
    return ApplyResult::Applied;
}

bool StatusEffects::remove(StatBlock& stats, std::string_view id) {
    for (std::size_t i = 0; i < active_.size(); ++i) {
        if (active_[i].effect->def.id == id) {
            removeAt(stats, i);
            return true;
        }
    }
    return false;
}

std::size_t StatusEffects::removeTagged(StatBlock& stats, std::string_view tag) {
    std::size_t n = 0;
    for (std::size_t i = active_.size(); i-- > 0;) {
        if (contains(active_[i].effect->tags, tag)) {
            removeAt(stats, i);
            ++n;
        }
    }
    return n;
}

void StatusEffects::clear(StatBlock& stats) {
    while (!active_.empty()) removeAt(stats, active_.size() - 1);
}

void StatusEffects::tick(StatBlock& stats, double dt) {
    for (std::size_t i = 0; i < active_.size();) {
        Active& a = active_[i];
        const StatusEffectDef& def = a.effect->def;
        // A tick that falls on the expiry still happens: 3 s at 1 s intervals is 3 ticks.
        const double span = a.remaining >= 0.0 ? std::min(dt, a.remaining) : dt;
        if (!def.tickStat.empty() && def.tickAmount != 0.0) {
            a.tickTimer += span;
            while (a.tickTimer + kEpsilon >= def.tickInterval) {
                a.tickTimer -= def.tickInterval;
                const double amount = def.tickAmount * a.stacks;
                if (amount > 0.0) {
                    stats.heal(def.tickStat, amount);
                } else {
                    stats.damage(def.tickStat, -amount);
                }
            }
        }
        if (a.remaining >= 0.0) {
            a.remaining -= dt;
            if (a.remaining <= kEpsilon) {
                ended_.push_back(def.id);
                removeAt(stats, i);
                continue;
            }
        }
        ++i;
    }
}

std::vector<std::string> StatusEffects::takeEnded() {
    std::vector<std::string> out;
    out.swap(ended_);
    return out;
}

int StatusEffects::stacks(std::string_view id) const {
    const Active* a = find(id);
    return a == nullptr ? 0 : a->stacks;
}

double StatusEffects::remaining(std::string_view id) const {
    const Active* a = find(id);
    return a == nullptr ? 0.0 : a->remaining;
}

bool StatusEffects::hasFlag(std::string_view flag) const {
    for (const Active& a : active_) {
        if (contains(a.effect->flags, flag)) return true;
    }
    return false;
}

void StatusEffects::addImmunity(std::string tag) {
    if (!contains(immunities_, tag)) immunities_.push_back(std::move(tag));
}

bool StatusEffects::removeImmunity(std::string_view tag) {
    const auto it = std::find(immunities_.begin(), immunities_.end(), tag);
    if (it == immunities_.end()) return false;
    immunities_.erase(it);
    return true;
}

StatusVisuals StatusEffects::visuals() const {
    StatusVisuals v;
    std::vector<const Active*> byOrder;
    for (const Active& a : active_) byOrder.push_back(&a);
    std::sort(byOrder.begin(), byOrder.end(),
              [](const Active* x, const Active* y) { return x->order < y->order; });
    for (const Active* a : byOrder) {
        const StatusEffectDef& d = a->effect->def;
        for (int c = 0; c < 4; ++c) {
            v.tint[c] = static_cast<std::uint8_t>((v.tint[c] * d.tint[c] + 127) / 255);
        }
        if (!d.palette.empty()) v.palette = d.palette;
        if (!d.emitter.empty() && !contains(v.emitters, d.emitter)) v.emitters.push_back(d.emitter);
        if (!d.icon.empty()) v.icons.push_back(d.icon);
    }
    return v;
}

void addStatusSystems(scene::Scene& scene) {
    scene.systems().add(scene::Phase::Gameplay, "status", [](scene::SystemContext& ctx) {
        for (const auto [e, statuses, stats] : ctx.registry.view<Statuses, Stats>().each()) {
            statuses.effects.tick(stats.block, static_cast<double>(ctx.dt));
            for (std::string& id : statuses.effects.takeEnded()) {
                ctx.events.enqueue(StatusEnded{.entity = e, .effect = std::move(id)});
            }
        }
    });
}

} // namespace obskur::rpg
