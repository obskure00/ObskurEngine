#include "rpg/items/items.hpp"

#include "core/log.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/scene.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <set>
#include <utility>

namespace obskur::rpg {

namespace {

constexpr float kGravity = 300.0f;    // units/s² for the pop arc
constexpr float kMagnetSpeed = 120.0f; // units/s towards the collector
constexpr float kCollectRadius = 4.0f;
constexpr float kReachZ = 24.0f; // a collector this far above or below is out of reach

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
        s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
        s.remove_suffix(1);
    return s;
}

std::vector<std::string_view> split(std::string_view text, char sep) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find(sep, start), text.size());
        const std::string_view part = trim(text.substr(start, end - start));
        if (!part.empty()) out.push_back(part);
        start = end + 1;
    }
    return out;
}

std::vector<std::string_view> words(std::string_view text) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) != 0) ++i;
        const std::size_t start = i;
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])) == 0) ++i;
        if (i > start) out.push_back(text.substr(start, i - start));
    }
    return out;
}

bool toInt(std::string_view s, int& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

bool toDouble(std::string_view s, double& out) {
    // strtod: Apple's libc++ has no floating-point from_chars.
    const std::string text(s);
    if (text.empty() || std::isspace(static_cast<unsigned char>(text.front())) != 0) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(out);
}

// "3" or "1-2" into [lo, hi].
bool toRange(std::string_view s, int& lo, int& hi) {
    const std::size_t dash = s.find('-');
    if (dash == std::string_view::npos) {
        if (!toInt(s, lo)) return false;
        hi = lo;
        return true;
    }
    return toInt(s.substr(0, dash), lo) && toInt(s.substr(dash + 1), hi) && lo <= hi;
}

// One loot entry: "<id> w<weight> x<min>-<max> L<min>-<max>" (all but the id optional).
bool parseEntry(std::string_view text, bool weighted, ItemLibrary::LootEntry& e,
                std::string& error) {
    const auto w = words(text);
    if (w.empty()) {
        error = "an empty entry";
        return false;
    }
    std::string_view id = w[0];
    if (id == "nothing") {
        e.kind = ItemLibrary::LootEntry::Kind::Nothing;
    } else if (id.starts_with("table:")) {
        e.kind = ItemLibrary::LootEntry::Kind::Table;
        id.remove_prefix(6);
    }
    e.id = std::string(id);
    for (std::size_t i = 1; i < w.size(); ++i) {
        const std::string_view part = w[i];
        const char tag = part.front();
        const std::string_view rest = part.substr(1);
        bool ok = false;
        if (tag == 'w' && weighted) {
            ok = toInt(rest, e.weight) && e.weight > 0;
        } else if (tag == 'x') {
            ok = toRange(rest, e.minCount, e.maxCount) && e.minCount >= 1;
        } else if (tag == 'L') {
            ok = toRange(rest, e.minLevel, e.maxLevel);
        }
        if (!ok) {
            error = std::format("'{}' in '{}' is not w<weight>, x<count> or L<levels>", part, text);
            return false;
        }
    }
    return true;
}

void merge(std::vector<ItemStack>& out, std::string_view item, int count) {
    for (ItemStack& s : out) {
        if (s.item == item) {
            s.count += count;
            return;
        }
    }
    out.push_back({std::string(item), count});
}

} // namespace

void registerItemRecords(data::Records& records) {
    records.registerType<ItemDef>("items");
    records.registerType<LootTableDef>("loot");
}

void registerItemTypes() {
    scene::registerComponent<Chest>();
    scene::registerComponent<Pickup>();
}

bool parseStacks(std::string_view text, std::vector<ItemStack>& out, std::string* error) {
    for (const std::string_view part : split(text, ',')) {
        ItemLibrary::LootEntry e;
        std::string why;
        if (!parseEntry(part, false, e, why) || e.kind != ItemLibrary::LootEntry::Kind::Item ||
            e.minCount != e.maxCount) {
            if (error != nullptr)
                *error = why.empty() ? std::format("'{}' is not <item> x<n>", part) : why;
            return false;
        }
        merge(out, e.id, e.minCount);
    }
    return true;
}

// --- ItemLibrary -------------------------------------------------------------------------------

std::optional<ItemLibrary> ItemLibrary::build(std::span<const ItemDef> items,
                                              std::span<const LootTableDef> tables,
                                              const StatSheet* sheet, const StatusLibrary* statuses,
                                              std::vector<std::string>* errors) {
    ItemLibrary lib;
    bool ok = true;
    const auto problem = [&](const std::string& id, const std::string& message) {
        ok = false;
        if (errors != nullptr) errors->push_back(id + ": " + message);
    };
    const auto checkStat = [&](const std::string& id, const std::string& stat) {
        if (sheet != nullptr && sheet->index(stat) == StatSheet::kNone) {
            problem(id, stat + " is not a stat");
        }
    };
    for (const ItemDef& def : items) {
        if (lib.items_.contains(def.id)) {
            problem(def.id, "defined twice");
            continue;
        }
        Item item;
        item.def = def;
        item.currency = def.category == "currency";
        if (def.stackSize < 1) problem(def.id, "stackSize must be 1 or more");
        for (const std::string_view step : split(def.use, ';')) {
            const auto w = words(step);
            UseStep u;
            const std::string_view verb = w[0];
            bool good = true;
            if ((verb == "heal" || verb == "damage") && w.size() == 3) {
                u.kind = verb == "heal" ? UseStep::Kind::Heal : UseStep::Kind::Damage;
                u.target = std::string(w[1]);
                good = toDouble(w[2], u.amount) && u.amount > 0.0;
                if (good) checkStat(def.id, u.target);
            } else if ((verb == "status" || verb == "cure" || verb == "event") && w.size() == 2) {
                u.kind = verb == "status" ? UseStep::Kind::Status
                         : verb == "cure" ? UseStep::Kind::Cure
                                          : UseStep::Kind::Event;
                u.target = std::string(w[1]);
                if (u.kind == UseStep::Kind::Status && statuses != nullptr &&
                    statuses->find(u.target) == nullptr) {
                    problem(def.id, u.target + " is not a status effect");
                }
            } else {
                good = false;
            }
            if (!good) {
                problem(def.id, std::format("use '{}' is not heal/damage <stat> <n>, status <id>, "
                                            "cure <tag> or event <name>",
                                            step));
                continue;
            }
            item.use.push_back(std::move(u));
        }
        // Modifiers: the status effect syntax, through a throwaway status def.
        if (!def.modifiers.empty()) {
            StatusEffectDef probe;
            probe.id = "item:" + def.id;
            probe.modifiers = def.modifiers;
            std::vector<std::string> why;
            const std::vector<StatDef> none;
            const auto empty = StatSheet::build(none);
            const auto parsed = StatusLibrary::build(std::span(&probe, 1),
                                                     sheet != nullptr ? *sheet : *empty, &why);
            if (!parsed) {
                for (std::string& w : why) {
                    const std::size_t colon = w.find(": ");
                    problem(def.id, colon == std::string::npos ? w : w.substr(colon + 2));
                }
            } else {
                item.modifiers = parsed->find(probe.id)->modifiers;
                for (Modifier& m : item.modifiers) m.source = "item:" + def.id;
            }
        }
        lib.items_.emplace(def.id, std::move(item));
    }
    for (const LootTableDef& def : tables) {
        if (lib.loot_.contains(def.id)) {
            problem(def.id, "defined twice");
            continue;
        }
        Loot loot;
        loot.def = def;
        if (def.rolls < 0) problem(def.id, "rolls must be 0 or more");
        std::string why;
        for (const std::string_view part : split(def.entries, ',')) {
            LootEntry e;
            if (!parseEntry(part, true, e, why)) {
                problem(def.id, why);
                continue;
            }
            loot.entries.push_back(std::move(e));
        }
        for (const std::string_view part : split(def.guaranteed, ',')) {
            LootEntry e;
            if (!parseEntry(part, false, e, why) || e.kind != LootEntry::Kind::Item) {
                problem(def.id,
                        why.empty() ? std::format("guaranteed '{}' is not an item", part) : why);
                continue;
            }
            loot.guaranteed.push_back(std::move(e));
        }
        lib.loot_.emplace(def.id, std::move(loot));
    }
    // References, then loops between tables.
    for (const auto& [id, loot] : lib.loot_) {
        for (const auto* list : {&loot.entries, &loot.guaranteed}) {
            for (const LootEntry& e : *list) {
                if (e.kind == LootEntry::Kind::Item && !lib.items_.contains(e.id)) {
                    problem(id, e.id + " is not an item");
                } else if (e.kind == LootEntry::Kind::Table && !lib.loot_.contains(e.id)) {
                    problem(id, e.id + " is not a loot table");
                }
            }
        }
    }
    for (const auto& [id, loot] : lib.loot_) {
        // Depth-first from each table: reaching it again is a loop.
        std::vector<std::string> stack{id};
        std::set<std::string> seen;
        bool loops = false;
        while (!stack.empty() && !loops) {
            const std::string at = stack.back();
            stack.pop_back();
            const auto it = lib.loot_.find(at);
            if (it == lib.loot_.end()) continue;
            for (const LootEntry& e : it->second.entries) {
                if (e.kind != LootEntry::Kind::Table) continue;
                if (e.id == id) loops = true;
                if (seen.insert(e.id).second) stack.push_back(e.id);
            }
        }
        if (loops) problem(id, "rolls itself through other tables");
    }
    if (!ok) return std::nullopt;
    return lib;
}

std::optional<ItemLibrary> ItemLibrary::fromRecords(const data::Records& records,
                                                    const StatSheet* sheet,
                                                    const StatusLibrary* statuses,
                                                    std::vector<std::string>* errors) {
    std::vector<ItemDef> items;
    for (const std::string& id : records.ids<ItemDef>())
        items.push_back(*records.find<ItemDef>(id));
    std::vector<LootTableDef> tables;
    for (const std::string& id : records.ids<LootTableDef>()) {
        tables.push_back(*records.find<LootTableDef>(id));
    }
    // Stock shops and character screens load records without a running stat
    // block. Equipment modifiers still need the project's stat definitions.
    if (!sheet &&
        std::ranges::any_of(items, [](const ItemDef& d) { return !d.modifiers.empty(); })) {
        auto defs = StatSheet::fromRecords(records, errors);
        if (!defs) return std::nullopt;
        return build(items, tables, &*defs, statuses, errors);
    }
    return build(items, tables, sheet, statuses, errors);
}

const ItemLibrary::Item* ItemLibrary::item(std::string_view id) const {
    const auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
}

const ItemLibrary::Loot* ItemLibrary::loot(std::string_view id) const {
    const auto it = loot_.find(id);
    return it == loot_.end() ? nullptr : &it->second;
}

std::vector<ItemStack> ItemLibrary::roll(std::string_view table, Rng& rng, int level) const {
    std::vector<ItemStack> out;
    if (const Loot* l = loot(table)) {
        rollInto(*l, rng, level, out);
    } else {
        log::warn("loot: no table {}", table);
    }
    return out;
}

void ItemLibrary::rollInto(const Loot& l, Rng& rng, int level, std::vector<ItemStack>& out) const {
    const auto count = [&](const LootEntry& e) { return rng.range(e.minCount, e.maxCount); };
    for (const LootEntry& e : l.guaranteed) merge(out, e.id, count(e));
    std::vector<const LootEntry*> open;
    std::uint32_t total = 0;
    for (const LootEntry& e : l.entries) {
        if (level < e.minLevel || level > e.maxLevel) continue;
        open.push_back(&e);
        total += static_cast<std::uint32_t>(e.weight);
    }
    if (total == 0) return;
    for (int r = 0; r < l.def.rolls; ++r) {
        std::uint32_t pick = rng.below(total);
        const LootEntry* chosen = open.back();
        for (const LootEntry* e : open) {
            const auto w = static_cast<std::uint32_t>(e->weight);
            if (pick < w) {
                chosen = e;
                break;
            }
            pick -= w;
        }
        switch (chosen->kind) {
        case LootEntry::Kind::Nothing:
            break;
        case LootEntry::Kind::Item:
            merge(out, chosen->id, count(*chosen));
            break;
        case LootEntry::Kind::Table:
            if (const Loot* nested = loot(chosen->id)) rollInto(*nested, rng, level, out);
            break;
        }
    }
}

// --- Inventory ---------------------------------------------------------------------------------

int Inventory::add(const ItemLibrary& library, std::string_view id, int count) {
    const ItemLibrary::Item* item = library.item(id);
    if (item == nullptr) {
        log::warn("inventory: no item {}", id);
        return count;
    }
    if (count <= 0) return 0;
    if (item->currency) {
        auto& balance = purse_[std::string(id)];
        const auto space = std::numeric_limits<std::int64_t>::max() - balance;
        const auto accepted = std::min<std::int64_t>(count, space);
        balance += accepted;
        return count - static_cast<int>(accepted);
    }
    const int stack = item->def.stackSize;
    for (ItemStack& s : slots_) {
        if (count == 0) break;
        if (s.item != id || s.count >= stack) continue;
        const int put = std::min(count, stack - s.count);
        s.count += put;
        count -= put;
    }
    while (count > 0 && static_cast<int>(slots_.size()) < capacity_) {
        const int put = std::min(count, stack);
        slots_.push_back({std::string(id), put});
        count -= put;
    }
    return count;
}

bool Inventory::fits(const ItemLibrary& library, std::string_view id, int count) const {
    Inventory copy = *this;
    return library.item(id) != nullptr && copy.add(library, id, count) == 0;
}

int Inventory::remove(std::string_view id, int count) {
    if (count <= 0) return 0;
    if (const auto it = purse_.find(id); it != purse_.end()) {
        const auto taken = std::min<std::int64_t>(it->second, count);
        it->second -= taken;
        if (it->second == 0) purse_.erase(it);
        return static_cast<int>(taken);
    }
    const std::string item(id); // id can point into the slot being erased
    int removed = 0;
    for (std::size_t i = slots_.size(); i-- > 0 && removed < count;) {
        if (slots_[i].item != item) continue;
        const int take = std::min(count - removed, slots_[i].count);
        slots_[i].count -= take;
        removed += take;
        if (slots_[i].count == 0) slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (removed && !has(item)) {
        for (auto& q : quick_)
            if (q == item) q.clear();
    }
    return removed;
}

bool Inventory::swapStacks(std::size_t from, std::size_t to) {
    if (from >= slots_.size() || to >= slots_.size() || from == to) return false;
    std::swap(slots_[from], slots_[to]);
    return true;
}

bool Inventory::assignQuick(const ItemLibrary& library, std::size_t slot, std::string_view item) {
    if (slot >= quick_.size()) return false;
    if (!item.empty()) {
        const auto* def = library.item(item);
        if (!def || def->use.empty() || !def->def.slot.empty() || !has(item) || def->currency)
            return false;
    }
    quick_[slot] = item;
    return true;
}

int Inventory::count(std::string_view id) const {
    if (const auto it = purse_.find(id); it != purse_.end()) {
        return static_cast<int>(
            std::min<std::int64_t>(it->second, std::numeric_limits<int>::max()));
    }
    int n = 0;
    for (const ItemStack& s : slots_) {
        if (s.item != id) continue;
        if (s.count > std::numeric_limits<int>::max() - n) return std::numeric_limits<int>::max();
        n += s.count;
    }
    return n;
}

std::optional<std::string> Inventory::checkRecords(const data::Records& records) const {
    for (const auto& stack : slots_) {
        const auto* item = records.find<ItemDef>(stack.item);
        if (!item) return "missing carried item " + stack.item;
        if (item->category == "currency" || stack.count > item->stackSize)
            return "incompatible carried stack " + stack.item;
    }
    for (const auto& id : quick_) {
        if (id.empty()) continue;
        const auto* item = records.find<ItemDef>(id);
        if (!item || item->use.empty() || !item->slot.empty()) return "invalid quick item " + id;
    }
    for (const auto& entry : purse_) {
        const auto* item = records.find<ItemDef>(entry.first);
        if (!item) return "missing currency " + entry.first;
        if (item->category != "currency") return "incompatible currency " + entry.first;
    }
    return std::nullopt;
}

void Inventory::discardMissing(const data::Records& records) {
    const auto missing = [&](const std::string& id) {
        if (records.find<ItemDef>(id)) return false;
        log::warn("Save references removed item {}", id);
        return true;
    };
    std::erase_if(slots_, [&](const auto& stack) { return missing(stack.item); });
    std::erase_if(purse_, [&](const auto& entry) { return missing(entry.first); });
    for (auto& q : quick_)
        if (!q.empty() && !has(q)) q.clear();
}

std::string Inventory::toJson() const {
    nlohmann::json j;
    j["capacity"] = capacity_;
    if (!quick_[0].empty() || !quick_[1].empty()) j["quick"] = quick_;
    j["slots"] = nlohmann::json::array();
    for (const ItemStack& s : slots_) j["slots"].push_back({s.item, s.count});
    j["purse"] = nlohmann::json::object();
    for (const auto& [id, n] : purse_) j["purse"][id] = n;
    return j.dump();
}

bool Inventory::fromJson(std::string_view json, std::string* error) {
    const auto j = nlohmann::json::parse(json, nullptr, false);
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!j.is_object() || !j.contains("slots") || !j["slots"].is_array()) {
        return fail("not an inventory");
    }
    Inventory out(capacity_);
    if (j.contains("capacity")) {
        const auto& capacity = j["capacity"];
        if (!capacity.is_number_unsigned() || !std::in_range<int>(capacity.get<std::uint64_t>()))
            return fail("invalid inventory capacity");
        out.capacity_ = capacity.get<int>();
    }
    if (out.capacity_ < 0 || std::cmp_greater(j["slots"].size(), out.capacity_))
        return fail("more slots than capacity");
    if (j.contains("purse")) {
        if (!j["purse"].is_object()) return fail("purse must be an object");
        for (const auto& [id, n] : j["purse"].items()) {
            if (id.empty() || !n.is_number_unsigned() || n == 0 ||
                !std::in_range<std::int64_t>(n.get<std::uint64_t>()))
                return fail("invalid currency or balance");
            out.purse_[id] = n.get<std::int64_t>();
        }
    }
    for (const auto& s : j["slots"]) {
        if (!s.is_array() || s.size() != 2 || !s[0].is_string() || !s[1].is_number_unsigned() ||
            s[1] == 0 || !std::in_range<int>(s[1].get<std::uint64_t>()))
            return fail("a slot must be [item, positive count]");
        const auto& id = s[0].get_ref<const std::string&>();
        if (id.empty() || out.purse_.contains(id)) return fail("invalid or conflicting slot item");
        out.slots_.push_back({id, s[1].get<int>()});
    }
    if (j.contains("quick")) {
        const auto& items = j["quick"];
        if (!items.is_array() || items.size() != out.quick_.size())
            return fail("invalid quick slots");
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (!items[i].is_string()) return fail("invalid quick slot item");
            auto id = items[i].get<std::string>();
            if (!id.empty() && (out.purse_.contains(id) || !out.has(id)))
                return fail("missing quick item");
            out.quick_[i] = std::move(id);
        }
    }
    *this = std::move(out);
    return true;
}

bool useItem(const ItemLibrary& library, Inventory& inventory, std::string_view id,
             StatBlock* stats, StatusEffects* statuses, std::vector<std::string>* events) {
    const ItemLibrary::Item* item = library.item(id);
    if (item == nullptr || item->use.empty() || !inventory.has(id)) return false;
    for (const ItemLibrary::UseStep& u : item->use) {
        switch (u.kind) {
        case ItemLibrary::UseStep::Kind::Heal:
            if (stats != nullptr) stats->heal(u.target, u.amount);
            break;
        case ItemLibrary::UseStep::Kind::Damage:
            if (stats != nullptr) stats->damage(u.target, u.amount);
            break;
        case ItemLibrary::UseStep::Kind::Status:
            if (stats != nullptr && statuses != nullptr) statuses->apply(*stats, u.target);
            break;
        case ItemLibrary::UseStep::Kind::Cure:
            if (stats != nullptr && statuses != nullptr) statuses->removeTagged(*stats, u.target);
            break;
        case ItemLibrary::UseStep::Kind::Event:
            if (events != nullptr) events->push_back(u.target);
            break;
        }
    }
    inventory.remove(id, 1);
    return true;
}

// --- Pickups and chests ------------------------------------------------------------------------

entt::entity spawnPickup(scene::Scene& scene, glm::vec3 pos, ItemStack stack, Rng& rng) {
    const entt::entity e = scene.spawn(pos);
    const float angle = rng.uniform(0.0f, 6.2831853f);
    const float speed = rng.uniform(20.0f, 40.0f);
    Pickup p;
    p.item = std::move(stack.item);
    p.count = stack.count;
    p.velocity = {std::cos(angle) * speed, std::sin(angle) * speed, 90.0f};
    p.groundZ = pos.z;
    p.landed = false;
    scene.registry().emplace<Pickup>(e, std::move(p));
    return e;
}

ItemSystems::ItemSystems(scene::Scene& scene, std::shared_ptr<const ItemLibrary> library,
                         WorldState* world)
    : scene_(&scene), library_(std::move(library)), world_(world) {
    registerItemTypes();
    scene.events().sink<Interacted>().connect<&ItemSystems::onInteracted>(*this);
    scene.systems().add(scene::Phase::Gameplay, "items",
                        [this](scene::SystemContext& ctx) { update(ctx); });
}

ItemSystems::~ItemSystems() {
    scene_->events().sink<Interacted>().disconnect<&ItemSystems::onInteracted>(*this);
    scene_->systems().remove("items");
}

void ItemSystems::onInteracted(const Interacted& hit) {
    opens_.emplace_back(hit.actor, hit.target);
}

void ItemSystems::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    // Chests opened by interactions of the previous step.
    std::vector<std::pair<entt::entity, entt::entity>> opens;
    opens.swap(opens_);
    for (const auto& [actor, e] : opens) {
        if (!reg.valid(e) || !reg.valid(actor)) continue;
        Chest* chest = reg.try_get<Chest>(e);
        if (chest == nullptr || chest->opened) continue;
        int level = chest->level;
        if (level <= 0) {
            const auto* st = reg.try_get<Stats>(actor);
            level = st != nullptr ? st->block.level() : 1;
        }
        std::vector<ItemStack> items;
        std::string why;
        if (!parseStacks(chest->items, items, &why)) log::warn("chest: items: {}", why);
        if (!chest->loot.empty()) {
            for (const ItemStack& s : library_->roll(chest->loot, ctx.rng, level)) {
                merge(items, s.item, s.count);
            }
        }
        const glm::vec3 at = [&] {
            const auto& t = reg.get<scene::Transform>(e);
            return glm::vec3{t.x, t.y, t.z};
        }();
        auto* inventory = reg.try_get<Inventory>(actor);
        for (const ItemStack& s : items) {
            const int left =
                inventory != nullptr ? inventory->add(*library_, s.item, s.count) : s.count;
            if (left < s.count)
                ctx.events.enqueue(
                    PickedUp{.collector = actor, .item = s.item, .count = s.count - left});
            if (left > 0) spawnPickup(*scene_, at, {s.item, left}, ctx.rng);
        }
        if (world_ != nullptr && reg.all_of<scene::PersistentId>(e)) {
            world_->setPersistentField(reg, e, "Chest", "opened", scene::FieldValue::ofBool(true));
        } else {
            chest->opened = true;
        }
        ctx.events.enqueue(ChestOpened{.actor = actor, .chest = e, .items = std::move(items)});
    }
    // An open chest is no longer something to use (also after a reload).
    for (const auto [e, chest, it] : reg.view<Chest, Interactable>().each()) {
        if (chest.opened) it.enabled = false;
    }

    // Pickups: the pop arc, then the magnet.
    std::vector<entt::entity> collected;
    for (const auto [e, p, t] : reg.view<Pickup, scene::Transform>().each()) {
        if (!p.landed) {
            p.velocity.z -= kGravity * ctx.dt;
            t.x += p.velocity.x * ctx.dt;
            t.y += p.velocity.y * ctx.dt;
            t.z += p.velocity.z * ctx.dt;
            if (t.z <= p.groundZ && p.velocity.z < 0.0f) {
                t.z = p.groundZ;
                p.velocity = glm::vec3{0.0f};
                p.landed = true;
            }
            continue;
        }
        entt::entity best = entt::null;
        float bestDist = p.magnetRadius;
        glm::vec3 target{0.0f};
        for (const auto [c, inv, pc, ct] :
             reg.view<Inventory, PlayerController, scene::Transform>().each()) {
            const glm::vec3 d{ct.x - t.x, ct.y - t.y, ct.z - t.z};
            const float dist = std::sqrt(d.x * d.x + d.y * d.y);
            if (std::abs(d.z) > kReachZ || dist > bestDist) continue;
            if (!inv.fits(*library_, p.item, 1)) continue;
            best = c;
            bestDist = dist;
            target = {ct.x, ct.y, ct.z};
        }
        if (best == entt::null) continue;
        if (bestDist <= kCollectRadius) {
            auto& inv = reg.get<Inventory>(best);
            const int left = inv.add(*library_, p.item, p.count);
            ctx.events.enqueue(
                PickedUp{.collector = best, .item = p.item, .count = p.count - left});
            p.count = left;
            if (left == 0) collected.push_back(e);
            continue;
        }
        const float step = std::min(kMagnetSpeed * ctx.dt, bestDist);
        t.x += (target.x - t.x) / bestDist * step;
        t.y += (target.y - t.y) / bestDist * step;
        t.z += (target.z - t.z) * std::min(1.0f, step / bestDist);
        p.groundZ = t.z;
    }
    for (const entt::entity e : collected) {
        if (world_ != nullptr && reg.all_of<scene::PersistentId>(e)) {
            world_->removeForGood(*scene_, e);
        } else {
            scene_->destroyLater(e);
        }
    }
}

} // namespace obskur::rpg
