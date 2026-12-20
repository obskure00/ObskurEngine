#include "app/inventory_panel.hpp"

#include "app/engine.hpp"
#include "app/options_screen.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <format>
#include <optional>

namespace obskur {
namespace {

constexpr int columns = 3;
constexpr int rowsShown = 3;
constexpr int width = 64;

bool consume(entt::registry& reg, entt::entity actor, const rpg::ItemLibrary& items,
             rpg::Inventory& bag, const std::string& id) {
    auto* stats = reg.try_get<rpg::Stats>(actor);
    auto* statuses = reg.try_get<rpg::Statuses>(actor);
    return rpg::useItem(items, bag, id, stats ? &stats->block : nullptr,
                        statuses ? &statuses->effects : nullptr);
}

// Keep fixed targets stable as focus, locale, stack counts and bindings change.
std::string fit(const ui::Theme* theme, std::string s, int pixels) {
    if (!theme || !theme->font) return s;
    std::replace(s.begin(), s.end(), '\n', ' ');
    const auto& font = *theme->font.font;
    if (ui::measureText(font, s).x <= pixels) return s;
    std::size_t end = 0;
    while (end < s.size()) {
        auto next = end + 1;
        while (next < s.size() && (static_cast<unsigned char>(s[next]) & 0xc0) == 0x80) ++next;
        if (ui::measureText(font, s.substr(0, next) + "..").x > pixels) break;
        end = next;
    }
    return s.substr(0, end) + "..";
}

struct Pickup {
    std::size_t index;
    rpg::ItemStack stack;
    bool pointer;
};

struct Panel {
    Engine& engine;
    ui::Screen& screen;
    entt::entity actor;
    std::shared_ptr<const rpg::ItemLibrary> items;
    std::vector<ui::Button*> slots;
    std::array<ui::Button*, 2> quick{};
    ui::Button* wear = nullptr;
    ui::Button* previous = nullptr;
    ui::Button* next = nullptr;
    int hoverTicks = 0;
    ui::Label* purse = nullptr;
    ui::Label* tip = nullptr;
    ui::Label* hint = nullptr;
    std::optional<Pickup> picked;
    input::ControlKind kind = input::ControlKind::KeyboardMouse;
    ui::Widget* rejected = nullptr;

    Panel(Engine& e, ui::Screen& s, const CharacterScreenDesc& d)
        : engine(e), screen(s), actor(d.actor), items(d.items) {}

    entt::registry& reg() { return engine.scene().registry(); }
    rpg::Inventory* bag() {
        return items && reg().valid(actor) ? reg().try_get<rpg::Inventory>(actor) : nullptr;
    }
    std::string name(const std::string& id) const {
        const auto* d = items->item(id);
        return d && !d->def.name.empty() ? localise(d->def.name) : id;
    }
    std::string key(std::string_view action) const {
        auto source = input::slotControl(engine.bindings(), action, kind);
        if (!source) return "-";
        auto label = controlLabel(*source);
        if (label == "LeftStick") return "L3";
        if (label == "RightStick") return "R3";
        return label;
    }
    std::size_t index(ui::Widget* w) const {
        return static_cast<std::size_t>(std::ranges::find(slots, w) - slots.begin());
    }

    void refresh() {
        auto* inv = bag();
        if (!inv) return;
        const auto& stacks = inv->slots();
        auto* theme = engine.uiTheme();
        for (std::size_t i = 0; i < slots.size(); ++i) {
            std::string text = "-";
            if (i < stacks.size()) {
                const auto& s = stacks[i];
                text = name(s.item);
                if (s.count > 1) text += std::format(" x{}", s.count);
                if (picked && picked->index == i) text = ">" + text;
            }
            slots[i]->text = fit(theme, text, width - 8);
        }
        std::string money;
        for (const auto& [id, count] : inv->purse()) {
            if (!money.empty()) money += "  ";
            money += std::format("{} {}", name(id), count);
        }
        purse->setText(fit(theme, money, purse->size.x));
        auto* focus = screen.focus();
        const auto selected = index(focus);
        std::string id;
        if (selected < stacks.size()) id = stacks[selected].item;
        for (std::size_t i = 0; i < quick.size(); ++i) {
            const auto& q = inv->quickSlots()[i];
            auto binding = key(i == 0 ? "quick1" : "quick2");
            quick[i]->text = fit(theme, binding + " " + (q.empty() ? "-" : name(q)), width - 8);
            if (focus == quick[i]) id = q;
        }
        if (picked) id = picked->stack.item;
        std::string detail;
        if (const auto* d = items->item(id)) {
            detail = name(id);
            if (!d->def.slot.empty()) {
                const auto* eq = reg().try_get<rpg::Equipment>(actor);
                const auto* old = eq ? items->item(eq->item(d->def.slot)) : nullptr;
                auto describe = [&](const rpg::ItemLibrary::Item& gear) {
                    return gear.def.modifiers.empty() ? name(gear.def.id) : gear.def.modifiers;
                };
                detail += "  " + (old ? describe(*old) : "-") + " > " + describe(*d);
            } else if (!d->def.description.empty())
                detail += "  " + localise(d->def.description);
            else if (!d->def.use.empty())
                detail += "  " + d->def.use;
        }
        tip->setText(fit(theme, detail, columns * width));
        if (rejected != focus) rejected = nullptr;
        std::string action = key("interact") + " " + localise("@character.pick");
        if (picked)
            action = key(engine.uiActions().confirm) + " " + localise("@character.drop") + "  " +
                     key(engine.uiActions().cancel) + " " + localise("@options.back");
        else if (rejected)
            action = localise("@character.reject");
        else if (std::ranges::find(quick, focus) != quick.end())
            action = key("interact") + " " + localise("@character.clear");
        hint->setText(fit(theme, action, columns * width));
    }

    bool activate(std::size_t i, bool gearOnly = false) {
        auto* inv = bag();
        if (!inv || i >= inv->slots().size()) return false;
        const auto id = inv->slots()[i].item;
        auto* d = items->item(id);
        if (!d) return false;
        if (d->def.slot.empty()) return !gearOnly && consume(reg(), actor, *items, *inv, id);
        auto* eq = reg().try_get<rpg::Equipment>(actor);
        if (!eq) return false;
        auto* stats = reg().try_get<rpg::Stats>(actor);
        auto* layers = reg().try_get<scene::SpriteLayers>(actor);
        scene::SpriteLayers fresh;
        if (rpg::equip(*items, *eq, id, inv, stats ? &stats->block : nullptr,
                       layers ? layers : &fresh) != rpg::EquipResult::Equipped)
            return false;
        if (!layers) reg().emplace<scene::SpriteLayers>(actor, std::move(fresh));
        return true;
    }

    bool drop(const Pickup& from, ui::Widget* target) {
        auto* inv = bag();
        if (!inv || from.index >= inv->slots().size() || inv->slots()[from.index] != from.stack)
            return false;
        if (target == wear) return activate(from.index, true);
        for (std::size_t i = 0; i < quick.size(); ++i)
            if (target == quick[i]) return inv->assignQuick(*items, i, from.stack.item);
        const auto dest = index(target);
        if (dest == from.index) return !from.pointer || activate(dest);
        return dest < slots.size() && inv->swapStacks(from.index, dest);
    }

    bool input(const ui::UiInput& in, ui::Widget* under) {
        auto& controls = engine.scene().input();
        if (auto source = controls.lastPressed()) kind = input::kindOf(*source);
        auto* inv = bag();
        if (!inv) {
            picked.reset();
            return false;
        }
        if (picked) {
            if (in.cancel || in.tab != 0) {
                picked.reset();
                return true;
            }
            if (picked->pointer && in.pointerHeld) {
                // A pointer can reach a different page without releasing.
                if (under && (under == previous || under == next)) {
                    if (++hoverTicks == 24) {
                        under->activate();
                        hoverTicks = 0;
                    }
                } else
                    hoverTicks = 0;
                return true;
            }
            if (!picked->pointer && !in.confirm && !in.click) return false;
            auto* target = picked->pointer || in.click ? under : screen.focus();
            if (target && !drop(*picked, target)) rejected = screen.focus();
            picked.reset();
            return true;
        }
        if (in.cancel || in.tab != 0 || (!in.click && !controls.pressed("interact"))) return false;
        auto* source = in.click ? under : screen.focus();
        auto i = index(source);
        if (i >= slots.size() || i >= inv->slots().size()) {
            if (!in.click) {
                for (std::size_t q = 0; q < quick.size(); ++q)
                    if (source == quick[q]) return inv->assignQuick(*items, q, "");
            }
            return false;
        }
        rejected = nullptr;
        screen.setFocus(source);
        hoverTicks = 0;
        picked = Pickup{i, inv->slots()[i], in.click};
        if (in.click && !in.pointerHeld) {
            if (!drop(*picked, source)) rejected = source;
            picked.reset();
        }
        return true;
    }
};
} // namespace

bool useQuickItem(Engine& engine, entt::entity actor, const rpg::ItemLibrary& items,
                  std::size_t index) {
    auto& reg = engine.scene().registry();
    auto* inv = reg.valid(actor) ? reg.try_get<rpg::Inventory>(actor) : nullptr;
    if (!inv || index >= inv->quickSlots().size()) return false;
    const auto id = inv->quickSlots()[index];
    return !id.empty() && consume(reg, actor, items, *inv, id);
}

void addInventoryPanel(Engine& engine, ui::Screen& screen, ui::Tabs& tabs,
                       const CharacterScreenDesc& desc) {
    auto panel = std::make_shared<Panel>(engine, screen, desc);
    auto& page = tabs.addPage("@character.inventory");
    auto& list = page.add<ui::ScrollView>("character.slots");
    auto* inv = panel->bag();
    int capacity = inv ? std::max(0, inv->capacity()) : 0;
    ui::Container* row = nullptr;
    auto slotId = [](int i) { return std::format("character.slot{}", i); };
    for (int i = 0; i < capacity; ++i) {
        if (i % columns == 0)
            row = &list.add<ui::Container>(std::format("character.row{}", i / columns),
                                           ui::Flow::Horizontal);
        auto& b = row->add<ui::Button>(slotId(i), "-", [panel, i] {
            bool ok = panel->activate(static_cast<std::size_t>(i));
            panel->rejected = ok ? nullptr : panel->screen.focus();
            panel->refresh();
        });
        b.size = {width, 0};
        panel->slots.push_back(&b);
        if (i >= columns) b.neighbours[static_cast<std::size_t>(ui::Dir::Up)] = slotId(i - columns);
        if (i + columns < capacity)
            b.neighbours[static_cast<std::size_t>(ui::Dir::Down)] = slotId(i + columns);
        else
            b.neighbours[static_cast<std::size_t>(ui::Dir::Down)] =
                i % columns == 2 ? "character.wear" : std::format("character.quick{}", i % columns);
    }
    if (auto* theme = engine.uiTheme(); theme && capacity > columns * rowsShown) {
        const int rowHeight = list.children().front()->measure(*theme).y;
        list.size = {0, rowsShown * rowHeight + (rowsShown - 1) * theme->gap};
    }
    auto& actions = page.add<ui::Container>("character.actions", ui::Flow::Horizontal);
    for (std::size_t i = 0; i < panel->quick.size(); ++i) {
        auto& b = actions.add<ui::Button>(std::format("character.quick{}", i), "-", [panel, i] {
            if (panel->items) useQuickItem(panel->engine, panel->actor, *panel->items, i);
            panel->refresh();
        });
        b.size = {width, 0};
        panel->quick[i] = &b;
    }
    panel->wear =
        &actions.add<ui::Button>("character.wear", "@character.wear", [&tabs] { tabs.select(1); });
    panel->wear->size = {width, 0};
    panel->tip = &page.add<ui::Label>("character.tooltip", "");
    panel->hint = &page.add<ui::Label>("character.hint", "");
    panel->hint->colour = "accent";
    if (const auto* theme = engine.uiTheme(); theme && theme->font)
        panel->tip->size = {columns * width, ui::measureText(*theme->font.font, "M").y};
    auto& footer = page.add<ui::Container>("character.footer", ui::Flow::Horizontal);
    panel->purse = &footer.add<ui::Label>("character.purse", "");
    panel->purse->size = {138, 0};
    if (capacity > columns * rowsShown) {
        panel->purse->size.x = 100;
        auto scroll = [&list](int direction) {
            auto& first = list.children().front();
            auto& second = list.children()[1];
            list.scroll += direction * rowsShown * (second->rect().pos.y - first->rect().pos.y);
        };
        panel->previous = &footer.add<ui::Button>("character.prev", "<", [scroll] { scroll(-1); });
        panel->next = &footer.add<ui::Button>("character.next", ">", [scroll] { scroll(1); });
    }
    footer.add<ui::Button>("character.back", "@options.back", [&engine, &screen] {
        if (screen.onCancel) screen.onCancel();
        engine.uiStack().close(&screen);
    });
    if (!panel->slots.empty()) screen.setFocus(panel->slots.front());
    panel->refresh();
    screen.onInput = [panel, &tabs](const ui::UiInput& in, ui::Widget* under) {
        if (tabs.active() != 0) {
            panel->picked.reset();
            return false;
        }
        bool taken = panel->input(in, under);
        panel->refresh();
        return taken;
    };
}

} // namespace obskur
