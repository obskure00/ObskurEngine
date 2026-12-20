#include "app/character_screen.hpp"

#include "app/engine.hpp"
#include "app/inventory_panel.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace obskur {

namespace {

std::string number(double v) {
    return std::abs(v - std::round(v)) < 1e-6
               ? std::format("{}", static_cast<long long>(std::round(v)))
               : std::format("{:.2f}", v);
}

struct State {
    Engine* engine = nullptr;
    CharacterScreenDesc desc;
    std::vector<ui::Button*> equipment; // per equipment slot
    std::vector<std::string> equipmentSlots;
    std::vector<ui::Label*> stats;
    std::vector<ui::Label*> abilities;

    entt::registry& reg() { return engine->scene().registry(); }
    bool alive() { return reg().valid(desc.actor); }

    std::string itemName(const std::string& id) const {
        const auto* item = desc.items ? desc.items->item(id) : nullptr;
        return item != nullptr && !item->def.name.empty() ? localise(item->def.name) : id;
    }

    void refresh() {
        if (!alive()) return;
        auto& r = reg();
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
        if (eq != nullptr && desc.items) {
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

    void activateEquipment(std::size_t i) {
        if (!alive()) return;
        auto& r = reg();
        auto* eq = r.try_get<rpg::Equipment>(desc.actor);
        if (eq == nullptr || !desc.items) return;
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

    addInventoryPanel(engine, screen, tabs, state->desc);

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
        if (const auto* eq = reg.try_get<rpg::Equipment>(state->desc.actor);
            eq && state->desc.items) {
            lines += eq->abilities(*state->desc.items).size();
        }
    }
    for (std::size_t i = 0; i < std::min<std::size_t>(lines, 8); ++i) {
        state->abilities.push_back(
            &known.add<ui::Label>(std::format("character.ability{}", i), ""));
    }

    state->refresh();
    // Keeps the state alive as long as the screen: refreshed each update (stats change).
    screen.onUpdate = [state] {
        if (!state->alive()) {
            state->engine->uiStack().popLater();
            return true;
        }
        state->refresh();
        return false;
    };
    return screen;
}

} // namespace obskur
