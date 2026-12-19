#include "app/character_screen.hpp"

#include "app/engine.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace obskur {

namespace {

constexpr int kSlotColumns = 3;
constexpr int kSlotRowsShown = 4; // more rows scroll

std::string number(double v) {
    return std::abs(v - std::round(v)) < 1e-6
               ? std::format("{}", static_cast<long long>(std::round(v)))
               : std::format("{:.2f}", v);
}

struct State {
    Engine* engine = nullptr;
    CharacterScreenDesc desc;
    std::vector<ui::Button*> slots;     // inventory
    std::vector<ui::Button*> equipment; // per equipment slot
    std::vector<std::string> equipmentSlots;
    std::vector<ui::Label*> stats;
    ui::Label* purse = nullptr;
    std::vector<ui::Label*> abilities;

    entt::registry& reg() { return engine->scene().registry(); }
    bool alive() { return reg().valid(desc.actor); }

    std::string itemName(const std::string& id) const {
        const auto* item = desc.items->item(id);
        return item != nullptr && !item->def.name.empty() ? item->def.name : id;
    }

    void refresh() {
        if (!alive()) return;
        auto& r = reg();
        const auto* inventory = r.try_get<rpg::Inventory>(desc.actor);
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (inventory == nullptr || i >= inventory->slots().size()) {
                slots[i]->text = "-";
                continue;
            }
            const rpg::ItemStack& s = inventory->slots()[i];
            slots[i]->text =
                s.count > 1 ? std::format("{} x{}", itemName(s.item), s.count) : itemName(s.item);
        }
        if (purse != nullptr) {
            std::string text;
            if (inventory != nullptr) {
                for (const auto& [currency, amount] : inventory->purse()) {
                    if (!text.empty()) text += "  ";
                    text += std::format("{} {}", itemName(currency), amount);
                }
            }
            purse->setText(text);
        }
        const auto* eq = r.try_get<rpg::Equipment>(desc.actor);
        for (std::size_t i = 0; i < equipment.size(); ++i) {
            const std::string_view item = eq != nullptr ? eq->item(equipmentSlots[i]) : "";
            equipment[i]->text = std::format("{}: {}", equipmentSlots[i],
                                             item.empty() ? "-" : itemName(std::string(item)));
        }
        const auto* st = r.try_get<rpg::Stats>(desc.actor);
        for (std::size_t i = 0; i < stats.size(); ++i) {
            const std::string& id = desc.stats[i];
            if (st == nullptr || !st->block.has(id)) {
                stats[i]->setText(id + " -");
                continue;
            }
            const auto* sheet = st->block.sheet();
            const std::size_t index = sheet != nullptr ? sheet->index(id) : rpg::StatSheet::kNone;
            const bool resource = index != rpg::StatSheet::kNone && sheet->def(index).resource;
            stats[i]->setText(resource
                                  ? std::format("{}  {} / {}", id, number(st->block.current(id)),
                                                number(st->block.get(id)))
                                  : std::format("{}  {}", id, number(st->block.get(id))));
        }
        // Abilities: known, then granted by equipment.
        std::vector<std::string> ids;
        if (const auto* a = r.try_get<rpg::Abilities>(desc.actor)) ids = rpg::splitList(a->known);
        if (eq != nullptr) {
            for (const std::string& g : eq->abilities(*desc.items)) {
                if (std::find(ids.begin(), ids.end(), g) == ids.end()) ids.push_back(g);
            }
        }
        for (std::size_t i = 0; i < abilities.size(); ++i) {
            if (i >= ids.size()) {
                abilities[i]->setText("");
                continue;
            }
            std::string line = ids[i];
            if (desc.abilities) {
                if (const auto* a = desc.abilities->find(ids[i])) {
                    line += std::format("  {}s", number(a->def.cooldown));
                    if (!a->def.cost.empty()) line += "  " + a->def.cost;
                }
            }
            abilities[i]->setText(line);
        }
    }

    void activateSlot(std::size_t i) {
        if (!alive()) return;
        auto& r = reg();
        auto* inventory = r.try_get<rpg::Inventory>(desc.actor);
        if (inventory == nullptr || i >= inventory->slots().size()) return;
        const std::string item = inventory->slots()[i].item;
        const auto* def = desc.items->item(item);
        if (def == nullptr) return;
        auto* st = r.try_get<rpg::Stats>(desc.actor);
        if (!def->def.slot.empty()) {
            if (auto* eq = r.try_get<rpg::Equipment>(desc.actor)) {
                rpg::equip(*desc.items, *eq, item, inventory, st != nullptr ? &st->block : nullptr,
                           &r.get_or_emplace<scene::SpriteLayers>(desc.actor));
            }
        } else if (!def->use.empty()) {
            auto* statuses = r.try_get<rpg::Statuses>(desc.actor);
            rpg::useItem(*desc.items, *inventory, item, st != nullptr ? &st->block : nullptr,
                         statuses != nullptr ? &statuses->effects : nullptr);
        }
        refresh();
    }

    void activateEquipment(std::size_t i) {
        if (!alive()) return;
        auto& r = reg();
        auto* eq = r.try_get<rpg::Equipment>(desc.actor);
        if (eq == nullptr) return;
        auto* st = r.try_get<rpg::Stats>(desc.actor);
        rpg::unequip(*desc.items, *eq, equipmentSlots[i], r.try_get<rpg::Inventory>(desc.actor),
                     st != nullptr ? &st->block : nullptr,
                     r.try_get<scene::SpriteLayers>(desc.actor));
        refresh();
    }
};

} // namespace

ui::Screen& pushCharacterScreen(Engine& engine, CharacterScreenDesc desc) {
    auto state = std::make_shared<State>();
    state->engine = &engine;
    state->desc = std::move(desc);
    auto& reg = engine.scene().registry();

    ui::Screen& screen = engine.uiStack().push("character");
    screen.pausesWorld = true;
    screen.modal = true;
    if (state->desc.onClose) screen.onCancel = state->desc.onClose;
    ui::Container& root = screen.root();
    root.background = "panel";
    ui::Tabs& tabs = root.add<ui::Tabs>("character.tabs");

    // Inventory: rows of three slots in a list that scrolls past four rows, so any capacity
    // fits; focus moving off the shown rows scrolls the list.
    ui::Container& items = tabs.addPage("@character.inventory");
    ui::ScrollView& list = items.add<ui::ScrollView>("character.slots");
    const auto* inventory =
        reg.valid(state->desc.actor) ? reg.try_get<rpg::Inventory>(state->desc.actor) : nullptr;
    const int capacity = inventory != nullptr ? std::max(inventory->capacity(), 0) : 0;
    ui::Container* row = nullptr;
    for (int i = 0; i < capacity; ++i) {
        if (i % kSlotColumns == 0) {
            row = &list.add<ui::Container>(std::format("character.row{}", i / kSlotColumns),
                                           ui::Flow::Horizontal);
        }
        auto& b = row->add<ui::Button>(std::format("character.slot{}", i), "-",
                                       [state, i] { state->activateSlot(std::size_t(i)); });
        b.size = {54, 0};
        state->slots.push_back(&b);
    }
    const int rows = (capacity + kSlotColumns - 1) / kSlotColumns;
    if (const ui::Theme* theme = engine.uiTheme(); theme != nullptr && rows > kSlotRowsShown) {
        const int rowHeight = list.children().front()->measure(*theme).y;
        list.size = {0, kSlotRowsShown * rowHeight + (kSlotRowsShown - 1) * theme->gap};
    }
    state->purse = &items.add<ui::Label>("character.purse", "");
    state->purse->colour = "textDisabled";

    // Equipment.
    ui::Container& worn = tabs.addPage("@character.equipment");
    worn.stretch = true;
    if (const auto* eq = reg.valid(state->desc.actor)
                             ? reg.try_get<rpg::Equipment>(state->desc.actor)
                             : nullptr) {
        for (std::size_t i = 0; i < eq->slots.size(); ++i) {
            state->equipmentSlots.push_back(eq->slots[i].name);
            auto& b = worn.add<ui::Button>("character.equip." + eq->slots[i].name, "",
                                           [state, i] { state->activateEquipment(i); });
            state->equipment.push_back(&b);
        }
    }

    // Stats.
    ui::Container& stats = tabs.addPage("@character.stats");
    for (const std::string& id : state->desc.stats) {
        state->stats.push_back(&stats.add<ui::Label>("character.stat." + id, ""));
    }

    // Abilities: one line each for those known now and those the worn items grant, room for
    // two more that equipping may add.
    ui::Container& known = tabs.addPage("@character.abilities");
    std::size_t lines = 2;
    if (reg.valid(state->desc.actor)) {
        if (const auto* a = reg.try_get<rpg::Abilities>(state->desc.actor)) {
            lines += rpg::splitList(a->known).size();
        }
        if (const auto* eq = reg.try_get<rpg::Equipment>(state->desc.actor)) {
            lines += eq->abilities(*state->desc.items).size();
        }
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(lines, 8); ++i) {
        state->abilities.push_back(
            &known.add<ui::Label>(std::format("character.ability{}", i), ""));
    }

    state->refresh();
    if (!state->slots.empty()) screen.setFocus("character.slot0");
    // Keeps the state alive as long as the screen: refreshed each update (stats change).
    screen.onUpdate = [state] {
        state->refresh();
        return false;
    };
    return screen;
}

} // namespace obskur
