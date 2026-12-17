// The host functions behind the Lua `stats`, `inventory`, `abilities` and `quests` modules (the
// prelude in script_api.cpp builds the modules). Every function but the quest ones takes an
// entity id first and returns nil when the entity is gone or lacks the component.

#include "script/script_host.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "script/api_ids.hpp"
#include "sim/scene/scene.hpp"

#include <glm/vec3.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::script {
namespace {

template <typename T>
T* componentOf(entt::registry* reg, lua_Integer id) {
    if (reg == nullptr) return nullptr;
    const auto e = toEntity(*reg, id);
    return e ? reg->try_get<T>(*e) : nullptr;
}

const char* resultName(rpg::UseResult r) {
    switch (r) {
    case rpg::UseResult::Used:
        return "used";
    case rpg::UseResult::Unknown:
        return "unknown";
    case rpg::UseResult::Cooldown:
        return "cooldown";
    case rpg::UseResult::Cost:
        return "cost";
    case rpg::UseResult::Busy:
        return "busy";
    case rpg::UseResult::Unable:
        return "unable";
    }
    return "unknown";
}

std::vector<std::string> knownList(const rpg::Abilities& a) {
    return rpg::splitList(a.known);
}

std::string joinList(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& s : items) {
        if (!out.empty()) out += ' ';
        out += s;
    }
    return out;
}

} // namespace

void ScriptHost::installRpgApi(sol::table& host) {
    auto registry = [this]() -> entt::registry* {
        return scene_ != nullptr ? &scene_->registry() : nullptr;
    };
    auto statsOf = [registry](lua_Integer id) -> rpg::StatBlock* {
        auto* s = componentOf<rpg::Stats>(registry(), id);
        return s != nullptr ? &s->block : nullptr;
    };

    // Stats.
    host.set_function("stat_has", [statsOf](lua_Integer id, const std::string& stat) {
        const rpg::StatBlock* s = statsOf(id);
        return s != nullptr && s->has(stat);
    });
    host.set_function("stat_get",
                      [statsOf](lua_Integer id, const std::string& stat,
                                const std::string& which) -> sol::optional<double> {
                          const rpg::StatBlock* s = statsOf(id);
                          if (s == nullptr || !s->has(stat)) return sol::nullopt;
                          if (which == "base") return s->base(stat);
                          if (which == "current") return s->current(stat);
                          return s->get(stat);
                      });
    host.set_function("stat_set", [statsOf](lua_Integer id, const std::string& stat,
                                            const std::string& which, double value) {
        rpg::StatBlock* s = statsOf(id);
        if (s == nullptr || !s->has(stat)) return false;
        if (which == "base") {
            s->setBase(stat, value);
        } else {
            s->setCurrent(stat, value);
        }
        return true;
    });
    // Positive amounts heal, negative ones damage; returns how much the current value moved.
    host.set_function(
        "stat_change",
        [statsOf](lua_Integer id, const std::string& stat, double amount) -> sol::optional<double> {
            rpg::StatBlock* s = statsOf(id);
            if (s == nullptr || !s->has(stat)) return sol::nullopt;
            return amount >= 0.0 ? s->heal(stat, amount) : s->damage(stat, -amount);
        });
    host.set_function("stat_level", [statsOf](lua_Integer id) -> sol::optional<lua_Integer> {
        const rpg::StatBlock* s = statsOf(id);
        if (s == nullptr) return sol::nullopt;
        return static_cast<lua_Integer>(s->level());
    });
    host.set_function("stat_set_level", [statsOf](lua_Integer id, lua_Integer level) {
        rpg::StatBlock* s = statsOf(id);
        if (s == nullptr) return false;
        s->setLevel(static_cast<int>(std::clamp<lua_Integer>(level, 1, 9999)));
        return true;
    });
    host.set_function("stat_add_modifier",
                      [statsOf](lua_Integer id, const std::string& stat, double value,
                                const std::string& kind, const std::string& source,
                                double duration) -> sol::optional<lua_Integer> {
                          rpg::StatBlock* s = statsOf(id);
                          if (s == nullptr || !s->has(stat)) return sol::nullopt;
                          rpg::Modifier m;
                          m.stat = stat;
                          m.value = value;
                          m.kind = kind == "percent"    ? rpg::ModifierKind::AddPercent
                                   : kind == "multiply" ? rpg::ModifierKind::Multiply
                                                        : rpg::ModifierKind::Flat;
                          m.source = source;
                          m.duration = duration;
                          return static_cast<lua_Integer>(s->addModifier(std::move(m)));
                      });
    host.set_function("stat_remove_modifier", [statsOf](lua_Integer id, lua_Integer modifier) {
        rpg::StatBlock* s = statsOf(id);
        return s != nullptr && modifier >= 0 &&
               s->removeModifier(static_cast<std::uint32_t>(modifier));
    });
    host.set_function(
        "stat_remove_source", [statsOf](lua_Integer id, const std::string& source) -> lua_Integer {
            rpg::StatBlock* s = statsOf(id);
            return s != nullptr ? static_cast<lua_Integer>(s->removeSource(source)) : 0;
        });

    // Inventory. add and fits need the item library; without one they add nothing.
    auto inventoryOf = [registry](lua_Integer id) {
        return componentOf<rpg::Inventory>(registry(), id);
    };
    host.set_function("inv_add",
                      [this, inventoryOf](lua_Integer id, const std::string& item,
                                          lua_Integer count) -> sol::optional<lua_Integer> {
                          rpg::Inventory* inv = inventoryOf(id);
                          if (inv == nullptr) return sol::nullopt;
                          const int n = static_cast<int>(std::max<lua_Integer>(count, 0));
                          if (services_.items == nullptr) return static_cast<lua_Integer>(n);
                          return static_cast<lua_Integer>(inv->add(*services_.items, item, n));
                      });
    host.set_function("inv_fits", [this, inventoryOf](lua_Integer id, const std::string& item,
                                                      lua_Integer count) {
        const rpg::Inventory* inv = inventoryOf(id);
        return inv != nullptr && services_.items != nullptr &&
               inv->fits(*services_.items, item, static_cast<int>(std::max<lua_Integer>(count, 0)));
    });
    host.set_function("inv_remove",
                      [inventoryOf](lua_Integer id, const std::string& item,
                                    lua_Integer count) -> sol::optional<lua_Integer> {
                          rpg::Inventory* inv = inventoryOf(id);
                          if (inv == nullptr) return sol::nullopt;
                          return static_cast<lua_Integer>(
                              inv->remove(item, static_cast<int>(std::max<lua_Integer>(count, 0))));
                      });
    host.set_function(
        "inv_count",
        [inventoryOf](lua_Integer id, const std::string& item) -> sol::optional<lua_Integer> {
            const rpg::Inventory* inv = inventoryOf(id);
            if (inv == nullptr) return sol::nullopt;
            return static_cast<lua_Integer>(inv->count(item));
        });
    host.set_function(
        "inv_purse",
        [inventoryOf](lua_Integer id, const std::string& currency) -> sol::optional<lua_Integer> {
            const rpg::Inventory* inv = inventoryOf(id);
            if (inv == nullptr) return sol::nullopt;
            const auto it = inv->purse().find(currency);
            return static_cast<lua_Integer>(it != inv->purse().end() ? it->second : 0);
        });
    host.set_function("inv_capacity", [inventoryOf](lua_Integer id) -> sol::optional<lua_Integer> {
        const rpg::Inventory* inv = inventoryOf(id);
        if (inv == nullptr) return sol::nullopt;
        return static_cast<lua_Integer>(inv->capacity());
    });
    // A list of { item = id, count = n }, one per slot in slot order.
    host.set_function(
        "inv_items", [inventoryOf](lua_Integer id, sol::this_state ts) -> sol::object {
            const rpg::Inventory* inv = inventoryOf(id);
            if (inv == nullptr) return sol::lua_nil;
            sol::state_view lua(ts);
            sol::table out = lua.create_table();
            lua_Integer i = 1;
            for (const rpg::ItemStack& s : inv->slots()) {
                out.raw_set(i++, lua.create_table_with("item", s.item, "count",
                                                       static_cast<lua_Integer>(s.count)));
            }
            return out;
        });
    // Uses one of the item on the entity's own stats and statuses. Returns whether it was used,
    // then a list of the event names its use steps raised.
    host.set_function("inv_use",
                      [this, registry](lua_Integer id, const std::string& item,
                                       sol::this_state ts) -> sol::variadic_results {
                          sol::variadic_results out;
                          entt::registry* reg = registry();
                          const auto e = reg != nullptr ? toEntity(*reg, id) : std::nullopt;
                          auto* inv = e ? reg->try_get<rpg::Inventory>(*e) : nullptr;
                          if (inv == nullptr || services_.items == nullptr) {
                              out.push_back(sol::make_object(ts, false));
                              return out;
                          }
                          auto* stats = reg->try_get<rpg::Stats>(*e);
                          auto* statuses = reg->try_get<rpg::Statuses>(*e);
                          std::vector<std::string> events;
                          const bool used = rpg::useItem(
                              *services_.items, *inv, item,
                              stats != nullptr ? &stats->block : nullptr,
                              statuses != nullptr ? &statuses->effects : nullptr, &events);
                          out.push_back(sol::make_object(ts, used));
                          sol::state_view lua(ts);
                          sol::table list = lua.create_table();
                          for (std::size_t i = 0; i < events.size(); ++i) {
                              list.raw_set(static_cast<lua_Integer>(i + 1), events[i]);
                          }
                          out.push_back(list);
                          return out;
                      });

    // Abilities.
    auto abilitiesOf = [registry](lua_Integer id) {
        return componentOf<rpg::Abilities>(registry(), id);
    };
    host.set_function("ability_use",
                      [this, registry](lua_Integer id, const std::string& ability,
                                       sol::optional<double> x, sol::optional<double> y,
                                       sol::optional<double> z) -> std::string {
                          entt::registry* reg = registry();
                          const auto e = reg != nullptr ? toEntity(*reg, id) : std::nullopt;
                          if (!e || services_.abilities == nullptr) return "unknown";
                          std::optional<glm::vec3> aim;
                          if (x && y) {
                              aim = glm::vec3{static_cast<float>(*x), static_cast<float>(*y),
                                              static_cast<float>(z.value_or(0.0))};
                          }
                          return resultName(services_.abilities->use(*e, ability, aim));
                      });
    host.set_function("ability_knows", [abilitiesOf](lua_Integer id, const std::string& ability) {
        const rpg::Abilities* a = abilitiesOf(id);
        if (a == nullptr) return false;
        const auto known = knownList(*a);
        return std::find(known.begin(), known.end(), ability) != known.end();
    });
    host.set_function("ability_known", [abilitiesOf](lua_Integer id, sol::this_state ts) {
        const rpg::Abilities* a = abilitiesOf(id);
        if (a == nullptr) return sol::object(sol::lua_nil);
        sol::state_view lua(ts);
        sol::table out = lua.create_table();
        lua_Integer i = 1;
        for (const std::string& k : knownList(*a)) out.raw_set(i++, k);
        return sol::object(out);
    });
    // Adds (learn) or removes the ability from the known list; false when nothing changed, or
    // when learning an ability the library does not have.
    host.set_function("ability_learn",
                      [this, abilitiesOf](lua_Integer id, const std::string& ability, bool learn) {
                          rpg::Abilities* a = abilitiesOf(id);
                          if (a == nullptr || ability.empty()) return false;
                          auto known = knownList(*a);
                          const auto it = std::find(known.begin(), known.end(), ability);
                          if (learn) {
                              if (it != known.end()) return false;
                              if (services_.abilities != nullptr &&
                                  services_.abilities->library().find(ability) == nullptr) {
                                  return false;
                              }
                              known.push_back(ability);
                          } else {
                              if (it == known.end()) return false;
                              known.erase(it);
                              a->cooldowns.erase(ability);
                          }
                          a->known = joinList(known);
                          return true;
                      });
    host.set_function(
        "ability_cooldown",
        [abilitiesOf](lua_Integer id, const std::string& ability) -> sol::optional<double> {
            const rpg::Abilities* a = abilitiesOf(id);
            if (a == nullptr) return sol::nullopt;
            const auto it = a->cooldowns.find(ability);
            return it != a->cooldowns.end() ? std::max(0.0, double{it->second}) : 0.0;
        });
    host.set_function("ability_current",
                      [abilitiesOf](lua_Integer id) -> sol::optional<std::string> {
                          const rpg::Abilities* a = abilitiesOf(id);
                          if (a == nullptr || a->current.empty()) return sol::nullopt;
                          return a->current;
                      });

    // Quests (M14.3).
    host.set_function("quest_start", [this](const std::string& id) {
        return services_.quests != nullptr && services_.quests->start(id);
    });
    host.set_function("quest_advance", [this](const std::string& id) {
        return services_.quests != nullptr && services_.quests->advance(id);
    });
    host.set_function("quest_set_stage", [this](const std::string& id, const std::string& stage) {
        return services_.quests != nullptr && services_.quests->setStage(id, stage);
    });
    host.set_function("quest_fail", [this](const std::string& id) {
        return services_.quests != nullptr && services_.quests->fail(id);
    });
    host.set_function("quest_objective", [this](const std::string& id, const std::string& name) {
        return services_.quests != nullptr && services_.quests->completeObjective(id, name);
    });
    // "active", "completed", "failed", or nil before it starts.
    host.set_function("quest_state", [this](const std::string& id) -> sol::optional<std::string> {
        if (services_.quests == nullptr) return sol::nullopt;
        const auto name = rpg::questStateName(services_.quests->state(id));
        if (name.empty()) return sol::nullopt;
        return std::string(name);
    });
    // The current stage's name, or nil.
    host.set_function("quest_stage", [this](const std::string& id) -> sol::optional<std::string> {
        if (services_.quests == nullptr) return sol::nullopt;
        std::string stage = services_.quests->stage(id);
        if (stage.empty()) return sol::nullopt;
        return stage;
    });
    host.set_function("quest_track", [this](const std::string& id) {
        if (services_.quests != nullptr) services_.quests->track(id);
    });
    host.set_function("quest_tracked", [this]() -> sol::optional<std::string> {
        if (services_.quests == nullptr) return sol::nullopt;
        std::string id = services_.quests->tracked();
        if (id.empty()) return sol::nullopt;
        return id;
    });
}

} // namespace obskur::script
