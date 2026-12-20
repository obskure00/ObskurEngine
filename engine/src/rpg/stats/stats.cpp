#include "rpg/stats/stats.hpp"

#include "core/log.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <map>

namespace obskur::rpg {

void registerStatRecords(data::Records& records) {
    records.registerType<StatDef>("stats");
    records.registerType<LevelCurve>("levels");
    records.registerType<ActorClass>("classes");
}

// --- StatSheet ---------------------------------------------------------------------------------

std::optional<StatSheet> StatSheet::build(std::span<const StatDef> defs,
                                          std::vector<std::string>* errors) {
    StatSheet sheet;
    bool ok = true;
    const auto problem = [&](std::string message) {
        ok = false;
        if (errors != nullptr) errors->push_back(std::move(message));
    };
    std::map<std::string, std::size_t, std::less<>> byId;
    for (const StatDef& d : defs) {
        if (d.id.empty() || d.id == "level") {
            problem(std::format("{}: a stat needs an id other than level", d.id));
            continue;
        }
        if (!byId.emplace(d.id, sheet.stats_.size()).second) {
            problem(std::format("{}: defined twice", d.id));
            continue;
        }
        Entry e;
        e.def = d;
        if (!d.formula.empty()) {
            std::string why;
            e.formula = Formula::compile(d.formula, &why);
            if (!e.formula) problem(std::format("{}: formula {}", d.id, why));
        }
        sheet.stats_.push_back(std::move(e));
    }
    for (std::size_t i = 0; i < sheet.stats_.size(); ++i) {
        Entry& e = sheet.stats_[i];
        if (!e.formula) continue;
        for (const std::string& name : e.formula->names()) {
            if (name == "level") {
                e.reads.push_back(kLevel);
                sheet.levelReaders_.push_back(i);
            } else if (const auto it = byId.find(name); it != byId.end()) {
                e.reads.push_back(it->second);
                sheet.stats_[it->second].readers.push_back(i);
            } else {
                e.reads.push_back(kNone);
                problem(std::format("{}: formula reads {}, which is not a stat", e.def.id, name));
            }
        }
    }
    // Dependencies first (depth-first, in definition order, so the order is stable).
    std::vector<int> state(sheet.stats_.size(), 0); // 0 new, 1 visiting, 2 done
    const std::function<void(std::size_t)> visit = [&](std::size_t i) {
        if (state[i] == 2) return;
        if (state[i] == 1) {
            problem(std::format("{}: its formula reads itself through other stats",
                                sheet.stats_[i].def.id));
            return;
        }
        state[i] = 1;
        for (const std::size_t r : sheet.stats_[i].reads) {
            if (r < sheet.stats_.size()) visit(r);
        }
        state[i] = 2;
        sheet.order_.push_back(i);
    };
    for (std::size_t i = 0; i < sheet.stats_.size(); ++i) visit(i);
    if (!ok) return std::nullopt;
    return sheet;
}

std::optional<StatSheet> StatSheet::fromRecords(const data::Records& records,
                                                std::vector<std::string>* errors) {
    std::vector<StatDef> defs;
    for (const std::string& id : records.ids<StatDef>()) defs.push_back(*records.find<StatDef>(id));
    return build(defs, errors);
}

std::size_t StatSheet::index(std::string_view id) const {
    for (std::size_t i = 0; i < stats_.size(); ++i) {
        if (stats_[i].def.id == id) return i;
    }
    return kNone;
}

// --- Progression -------------------------------------------------------------------------------

std::optional<Progression> Progression::make(const LevelCurve& curve, std::string_view growth,
                                             std::string* error) {
    Progression p;
    std::string why;
    auto xp = Formula::compile(curve.xp, &why);
    if (!xp) {
        if (error != nullptr) *error = std::format("{}: xp {}", curve.id, why);
        return std::nullopt;
    }
    for (const std::string& name : xp->names()) {
        if (name != "level") {
            if (error != nullptr)
                *error = std::format("{}: xp reads {}; only level", curve.id, name);
            return std::nullopt;
        }
    }
    p.xp = std::move(*xp);
    p.maxLevel = std::max(1, curve.maxLevel);
    // "vit 2, str 1.5", "vit=2 str=1.5", "vit: 2".
    std::string text(growth);
    for (char& c : text) {
        if (c == ',' || c == '=' || c == ':' || c == '\t') c = ' ';
    }
    std::vector<std::string> words;
    for (std::size_t i = 0; i < text.size();) {
        while (i < text.size() && text[i] == ' ') ++i;
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ') ++i;
        if (i > start) words.push_back(text.substr(start, i - start));
    }
    if (words.size() % 2 != 0) {
        if (error != nullptr)
            *error = std::format("growth \"{}\": pairs of stat and amount", growth);
        return std::nullopt;
    }
    for (std::size_t i = 0; i < words.size(); i += 2) {
        char* end = nullptr;
        const double amount = std::strtod(words[i + 1].c_str(), &end);
        if (end == words[i + 1].c_str() || *end != '\0' || !std::isfinite(amount)) {
            if (error != nullptr) *error = std::format("growth: {} is not a number", words[i + 1]);
            return std::nullopt;
        }
        p.growth.emplace_back(words[i], amount);
    }
    return p;
}

std::optional<Progression> Progression::fromClass(const data::Records& records,
                                                  std::string_view classId, std::string* error) {
    const ActorClass* cls = records.find<ActorClass>(classId);
    if (cls == nullptr) {
        if (error != nullptr) *error = std::format("no class {}", classId);
        return std::nullopt;
    }
    const LevelCurve* curve = records.get(cls->curve);
    if (curve == nullptr) {
        if (error != nullptr) *error = std::format("{}: no level curve {}", classId, cls->curve.id);
        return std::nullopt;
    }
    return make(*curve, cls->growth, error);
}

std::int64_t Progression::toReach(int level) const {
    const double v = xp.evaluate([level](std::size_t) { return static_cast<double>(level); });
    // Round only inside the signed range. llround has no portable result on overflow.
    constexpr auto maximum = std::numeric_limits<std::int64_t>::max();
    if (v >= static_cast<double>(maximum)) return maximum;
    if (v <= 1.0) return 1;
    return static_cast<std::int64_t>(std::llround(v));
}

// --- StatBlock ---------------------------------------------------------------------------------

StatBlock::StatBlock(std::shared_ptr<const StatSheet> sheet) : sheet_(std::move(sheet)) {
    const std::size_t n = sheet_ ? sheet_->size() : 0;
    bases_.resize(n);
    current_.resize(n);
    depleted_.assign(n, false);
    values_.resize(n);
    dirty_.assign(n, true);
    for (std::size_t i = 0; i < n; ++i) bases_[i] = sheet_->def(i).value;
    for (std::size_t i = 0; i < n; ++i) {
        if (sheet_->def(i).resource) current_[i] = get(i); // resources start full
    }
}

bool StatBlock::has(std::string_view stat) const {
    return sheet_ && sheet_->index(stat) != StatSheet::kNone;
}

double StatBlock::get(std::string_view stat) const {
    if (!sheet_) return 0.0;
    const std::size_t i = sheet_->index(stat);
    return i == StatSheet::kNone ? 0.0 : get(i);
}

double StatBlock::get(std::size_t stat) const {
    if (stat >= values_.size()) return 0.0;
    if (dirty_[stat]) compute(stat);
    return values_[stat];
}

void StatBlock::compute(std::size_t stat) const {
    const StatSheet::Entry& e = sheet_->stats_[stat];
    double v = bases_[stat];
    if (e.formula) {
        v = e.formula->evaluate([&](std::size_t name) {
            const std::size_t r = e.reads[name];
            if (r == StatSheet::kLevel) return static_cast<double>(level_);
            return r < values_.size() ? get(r) : 0.0;
        });
    }
    double flat = 0.0;
    double percent = 0.0;
    double factor = 1.0;
    for (const Mod& m : mods_) { // in the order they were added
        if (m.stat != stat) continue;
        switch (m.m.kind) {
        case ModifierKind::Flat:
            flat += m.m.value;
            break;
        case ModifierKind::AddPercent:
            percent += m.m.value;
            break;
        case ModifierKind::Multiply:
            factor *= m.m.value;
            break;
        }
    }
    v = (v + flat) * (1.0 + percent) * factor;
    values_[stat] = std::clamp(v, e.def.min, std::max(e.def.min, e.def.max));
    dirty_[stat] = false;
    ++computations_;
}

void StatBlock::markDirty(std::size_t stat) {
    if (stat >= dirty_.size()) return;
    // The stat and everything that reads it, however indirectly.
    std::vector<std::size_t> todo{stat};
    while (!todo.empty()) {
        const std::size_t s = todo.back();
        todo.pop_back();
        if (dirty_[s] && s != stat) continue; // its readers are marked already
        dirty_[s] = true;
        for (const std::size_t r : sheet_->stats_[s].readers) todo.push_back(r);
    }
    // Resources whose max may have changed stay within it.
    for (std::size_t i = 0; i < current_.size(); ++i) {
        if (sheet_->def(i).resource && dirty_[i]) clampResource(i);
    }
}

void StatBlock::clampResource(std::size_t stat) {
    const double max = get(stat);
    if (current_[stat] > max) current_[stat] = max;
}

double StatBlock::base(std::string_view stat) const {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    return i == StatSheet::kNone ? 0.0 : bases_[i];
}

void StatBlock::setBase(std::string_view stat, double value) {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    if (i == StatSheet::kNone || bases_[i] == value) return;
    bases_[i] = value;
    markDirty(i);
}

void StatBlock::setLevel(int level) {
    if (!sheet_ || level == level_) return;
    level_ = level;
    for (const std::size_t s : sheet_->levelReaders_) markDirty(s);
}

std::uint32_t StatBlock::addModifier(Modifier m) {
    const std::size_t i = sheet_ ? sheet_->index(m.stat) : StatSheet::kNone;
    if (i == StatSheet::kNone) {
        log::warn("stats: a modifier from {} names no stat {}", m.source, m.stat);
        return 0;
    }
    const std::uint32_t id = nextMod_++;
    mods_.push_back({id, i, std::move(m)});
    markDirty(i);
    return id;
}

bool StatBlock::removeModifier(std::uint32_t id) {
    const auto it =
        std::find_if(mods_.begin(), mods_.end(), [id](const Mod& m) { return m.id == id; });
    if (it == mods_.end()) return false;
    const std::size_t stat = it->stat;
    mods_.erase(it);
    markDirty(stat);
    return true;
}

std::size_t StatBlock::removeSource(std::string_view source) {
    std::vector<std::size_t> touched;
    std::size_t removed = 0;
    for (auto it = mods_.begin(); it != mods_.end();) {
        if (it->m.source == source) {
            touched.push_back(it->stat);
            it = mods_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    for (const std::size_t s : touched) markDirty(s);
    return removed;
}

void StatBlock::tick(double dt) {
    std::vector<std::size_t> touched;
    for (auto it = mods_.begin(); it != mods_.end();) {
        if (it->m.duration >= 0.0) {
            it->m.duration -= dt;
            if (it->m.duration <= 1e-9) {
                touched.push_back(it->stat);
                it = mods_.erase(it);
                continue;
            }
        }
        ++it;
    }
    for (const std::size_t s : touched) markDirty(s);
}

double StatBlock::current(std::string_view stat) const {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    if (i == StatSheet::kNone) return 0.0;
    return sheet_->def(i).resource ? current_[i] : get(i);
}

void StatBlock::setCurrent(std::string_view stat, double value) {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    if (i == StatSheet::kNone || !sheet_->def(i).resource) return;
    const double before = current_[i];
    if (value < before) {
        damage(stat, before - value);
    } else {
        heal(stat, value - before);
    }
}

double StatBlock::damage(std::string_view stat, double amount) {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    if (i == StatSheet::kNone || !sheet_->def(i).resource || amount <= 0.0) return 0.0;
    const double taken = std::min(amount, current_[i]);
    current_[i] -= taken;
    if (current_[i] <= 0.0 && !depleted_[i]) {
        current_[i] = 0.0;
        depleted_[i] = true;
        if (sheet_->def(i).deathAtZero) {
            depletedQueue_.push_back(sheet_->def(i).id);
            if (onDepleted) onDepleted(sheet_->def(i).id);
        }
    }
    return taken;
}

double StatBlock::heal(std::string_view stat, double amount) {
    const std::size_t i = sheet_ ? sheet_->index(stat) : StatSheet::kNone;
    if (i == StatSheet::kNone || !sheet_->def(i).resource || amount <= 0.0) return 0.0;
    const double given = std::min(amount, std::max(0.0, get(i) - current_[i]));
    current_[i] += given;
    if (current_[i] > 0.0) depleted_[i] = false;
    return given;
}

std::vector<std::string> StatBlock::takeDepleted() {
    std::vector<std::string> out;
    out.swap(depletedQueue_);
    return out;
}

int StatBlock::addExperience(std::int64_t amount, const Progression& progression) {
    if (!sheet_ || amount <= 0) return 0;
    // Two nonnegative signed amounts fit together in an unsigned word. Spend from
    // the full total so crossing the signed limit does not lose the remainder.
    auto total = static_cast<std::uint64_t>(std::max<std::int64_t>(0, xp_)) +
                 static_cast<std::uint64_t>(amount);
    int gained = 0;
    while (level_ < progression.maxLevel) {
        const auto cost = static_cast<std::uint64_t>(progression.toReach(level_ + 1));
        if (total < cost) break;
        total -= cost;
        ++gained;
        setLevel(level_ + 1);
        for (const auto& [stat, per] : progression.growth) setBase(stat, base(stat) + per);
    }
    // Below the cap, the remainder is smaller than the next signed cost.
    xp_ = level_ >= progression.maxLevel ? 0 : static_cast<std::int64_t>(total);
    return gained;
}

// --- The Stats system --------------------------------------------------------------------------

void addStatSystems(scene::Scene& scene) {
    scene.systems().add(scene::Phase::Gameplay, "stats", [](scene::SystemContext& ctx) {
        for (const auto [e, stats] : ctx.registry.view<Stats>().each()) {
            stats.block.tick(static_cast<double>(ctx.dt));
            for (std::string& stat : stats.block.takeDepleted()) {
                ctx.events.enqueue(Died{.entity = e, .stat = std::move(stat)});
            }
        }
    });
}

} // namespace obskur::rpg
