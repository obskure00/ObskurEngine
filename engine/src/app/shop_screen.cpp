#include "app/engine.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/shops/shops.hpp"
#include "sim/anim/animator.hpp"
#include "sim/data/records.hpp"
#include "ui/widgets.hpp"
#include <format>
namespace obskur {
void Engine::updateSchedules(bool arrival) {
    auto& reg = scene().registry();
    const int hour = int(scene().environment().timeOfDay);
    for (auto [actor, npc, t] : reg.view<rpg::Npc, scene::Transform>().each()) {
        auto* def = records().find<rpg::NpcDef>(npc.def);
        if (!def || def->schedule.empty()) continue;
        auto at = rpg::appointment(def->schedule, hour);
        if (!at) continue;
        auto target = spawnPoint(at->spawn);
        if (!target) continue;
        if (arrival)
            scene().teleport(actor, *target);
        else {
            auto grid = rpg::NavGrid::build(scene().map(), {}, {});
            auto from = grid.locate({t.x, t.y, t.z}), to = grid.locate(*target);
            if (!from || !to) continue;
            auto route = rpg::findPath(grid, *from, *to);
            if (!route) continue;
            auto names = scene().systems().names(scene::Phase::Gameplay);
            if (std::find(names.begin(), names.end(), "steering") == names.end())
                rpg::addSteering(scene());
            route->points.push_back(*target);
            rpg::setPath(reg.get_or_emplace<rpg::NavMover>(actor), std::move(route->points));
        }
        if (auto* anim = reg.try_get<anim::Animator>(actor)) anim->play(at->activity);
    }
}
bool Engine::openShop(std::string_view id, entt::entity actor) {
    auto* def = records().find<rpg::ShopDef>(id);
    auto lib = rpg::ItemLibrary::fromRecords(records());
    if (!def || !lib || !scene().registry().valid(actor) ||
        !scene().registry().all_of<rpg::Inventory>(actor))
        return false;
    auto stock = rpg::parseStock(def->stock);
    if (!stock) return false;
    struct State {
        rpg::ShopDef shop;
        rpg::ItemLibrary items;
        std::vector<rpg::Stock> stock;
        std::vector<std::string> ids;
        std::size_t selected = 0;
        int n = 1;
        bool buy = true;
    };
    auto state = std::make_shared<State>(State{*def, std::move(*lib), std::move(*stock), {}});
    for (auto& line : state->stock)
        if (line.flag.empty() || world().flag(line.flag)) state->ids.push_back(line.item);
    for (auto& slot : scene().registry().get<rpg::Inventory>(actor).slots())
        if (!slot.item.empty() && std::ranges::find(state->ids, slot.item) == state->ids.end())
            state->ids.push_back(slot.item);
    if (state->ids.empty()) return false;
    auto& screen = uiStack().push("shop");
    screen.pausesWorld = screen.modal = true;
    auto& root = screen.root();
    root.background = "panel";
    auto& tabs = root.add<ui::Container>("tabs", ui::Flow::Horizontal);
    auto& buy = tabs.add<ui::Button>("buy", "@shop.buy", [state] { state->buy = true; });
    auto& sell = tabs.add<ui::Button>("sell", "@shop.sell", [state] { state->buy = false; });
    buy.neighbours[static_cast<std::size_t>(ui::Dir::Down)] = "trade";
    sell.neighbours[static_cast<std::size_t>(ui::Dir::Down)] = "trade";
    tabs.add<ui::Button>("back", "@options.back", [this] { uiStack().popLater(); });
    auto& label = root.add<ui::Label>("stock", "");
    auto& comparison = root.add<ui::Label>("compare", "");
    auto& row = root.add<ui::Container>("actions", ui::Flow::Horizontal);
    row.add<ui::Button>("prev", "<", [state] {
        state->selected = (state->selected + state->ids.size() - 1) % state->ids.size();
    });
    row.add<ui::Button>("next", ">",
                        [state] { state->selected = (state->selected + 1) % state->ids.size(); });
    row.add<ui::Button>("less", "-", [state] { state->n = std::max(1, state->n - 1); });
    row.add<ui::Button>("more", "+", [state] { state->n = std::min(99, state->n + 1); });
    auto& result = root.add<ui::Label>("result", "");
    row.add<ui::Button>("trade", "@shop.trade", [this, state, actor, &result] {
        auto& reg = scene().registry();
        if (!reg.valid(actor)) return;
        auto* inv = reg.try_get<rpg::Inventory>(actor);
        if (!inv) return;
        auto& s = *state;
        auto& item = s.ids[s.selected];
        rpg::ShopService service{s.shop, s.items, world()};
        auto outcome = service.trade(*inv, item, s.n, s.buy);
        switch (outcome) {
        case rpg::Trade::Bought:
            scene().events().enqueue(rpg::ItemBought{s.shop.id, item, s.n});
            break;
        case rpg::Trade::Sold:
            scene().events().enqueue(rpg::ItemSold{s.shop.id, item, s.n});
            break;
        case rpg::Trade::NoRoom:
            result.setText("@shop.full");
            return;
        case rpg::Trade::NotEnoughMoney:
            result.setText("@shop.poor");
            return;
        default:
            result.setText("@shop.unavailable");
            return;
        }
        quests().refresh();
        result.setText("@shop.success");
    });
    screen.onUpdate = [this, state, actor, &label, &comparison] {
        auto& reg = scene().registry();
        auto* inv = reg.valid(actor) ? reg.try_get<rpg::Inventory>(actor) : nullptr;
        if (!inv) {
            uiStack().popLater();
            return true;
        }
        auto& s = *state;
        auto& item = s.ids[s.selected];
        rpg::ShopService service{s.shop, s.items, world()};
        auto it = std::ranges::find(s.stock, item, &rpg::Stock::item);
        int left = it == s.stock.end() ? 0 : service.stock(*it);
        label.setText(std::format("{} {} x{} = {} {} ({})", s.buy ? "+" : "-", item, s.n,
                                  std::int64_t(service.price(item, s.buy)) * s.n, s.shop.currency,
                                  inv->count(s.shop.currency)));
        comparison.setText(std::format("{} / {}", inv->count(item), left));
        auto* gear = reg.try_get<rpg::Equipment>(actor);
        if (auto* d = s.items.item(item); gear && d && !d->def.slot.empty()) {
            auto* old = s.items.item(gear->item(d->def.slot));
            comparison.setText((old ? old->def.modifiers : "-") + " > " + d->def.modifiers);
        }
        return false;
    };
    return true;
}
} // namespace obskur
