#include "app/journal_screen.hpp"

#include "app/engine.hpp"
#include "rpg/quests/quests.hpp"
#include "ui/widgets.hpp"

#include <format>
#include <memory>
#include <string>
#include <vector>

namespace obskur {
namespace {

constexpr std::size_t kObjectiveLines = 6;
constexpr int kListWidth = 84;
constexpr int kDetailWidth = 128;
constexpr int kListRowsShown = 6;

struct State {
    Engine* engine = nullptr;
    std::vector<std::string> ids; // the list's quests, in button order
    std::vector<ui::Button*> buttons;
    ui::Label* title = nullptr;
    ui::Label* status = nullptr;
    ui::Label* description = nullptr;
    std::vector<ui::Label*> objectives;
    const ui::Widget* shown = nullptr; // the button whose quest the details show

    void show(std::size_t index) {
        rpg::QuestTracker& quests = engine->quests();
        const auto v = index < ids.size() ? quests.view(ids[index]) : std::nullopt;
        for (ui::Label* l : objectives) l->visible = false;
        if (!v) {
            title->setText("");
            status->setText("");
            description->setText("");
            return;
        }
        title->setText(v->name);
        std::string s;
        if (v->state == rpg::QuestState::Completed) s = "@journal.completed";
        if (v->state == rpg::QuestState::Failed) s = "@journal.failed";
        if (v->state == rpg::QuestState::Active && quests.tracked() == v->id)
            s = "@journal.tracked";
        status->setText(s);
        description->setText(v->description);
        for (std::size_t i = 0; i < v->objectives.size() && i < objectives.size(); ++i) {
            const auto& o = v->objectives[i];
            std::string line = (o.done ? "+ " : "- ") + o.text;
            if (o.needed > 1) line += std::format(" {}/{}", o.count, o.needed);
            objectives[i]->setText(line);
            objectives[i]->colour = o.done ? "textDisabled" : "text";
            objectives[i]->visible = true;
        }
    }
};

} // namespace

ui::Screen& pushJournalScreen(Engine& engine, JournalScreenDesc desc) {
    auto state = std::make_shared<State>();
    state->engine = &engine;

    ui::Screen& screen = engine.uiStack().push("journal");
    screen.pausesWorld = true;
    screen.modal = true;
    if (desc.onClose) screen.onCancel = desc.onClose;
    ui::Container& root = screen.root();
    root.background = "panel";
    root.add<ui::Label>("journal.title", "@journal.title").colour = "accent";
    ui::Container& body = root.add<ui::Container>("journal.body", ui::Flow::Horizontal);

    // The list: a button per started quest.
    ui::ScrollView& list = body.add<ui::ScrollView>("journal.list");
    const auto journal = engine.quests().journal();
    for (std::size_t i = 0; i < journal.size(); ++i) {
        const auto& q = journal[i];
        auto& b = list.add<ui::Button>(std::format("journal.quest{}", i), q.name, [state, i] {
            rpg::QuestTracker& quests = state->engine->quests();
            if (i < state->ids.size() && quests.state(state->ids[i]) == rpg::QuestState::Active) {
                quests.track(state->ids[i]);
                state->show(i);
            }
        });
        b.size = {kListWidth, 0};
        state->ids.push_back(q.id);
        state->buttons.push_back(&b);
    }
    if (journal.empty()) {
        list.add<ui::Label>("journal.empty", "@journal.empty").colour = "textDisabled";
    }
    if (const ui::Theme* theme = engine.uiTheme();
        theme != nullptr && journal.size() > static_cast<std::size_t>(kListRowsShown)) {
        const int rowHeight = list.children().front()->measure(*theme).y;
        list.size = {0, kListRowsShown * rowHeight + (kListRowsShown - 1) * theme->gap};
    }

    // The details of the focused quest.
    ui::Container& details = body.add<ui::Container>("journal.details", ui::Flow::Vertical);
    details.size = {kDetailWidth, 0};
    state->title = &details.add<ui::Label>("journal.name", "");
    state->status = &details.add<ui::Label>("journal.status", "");
    state->status->colour = "accent";
    state->description = &details.add<ui::Label>("journal.description", "");
    state->description->wrapWidth = kDetailWidth;
    state->description->colour = "textDisabled";
    for (std::size_t i = 0; i < kObjectiveLines; ++i) {
        auto& l = details.add<ui::Label>(std::format("journal.objective{}", i), "");
        l.wrapWidth = kDetailWidth;
        l.visible = false;
        state->objectives.push_back(&l);
    }
    state->show(0);

    // The details follow the focus.
    screen.onUpdate = [state, &screen] {
        const ui::Widget* focus = screen.focus();
        if (focus != state->shown) {
            state->shown = focus;
            for (std::size_t i = 0; i < state->buttons.size(); ++i) {
                if (state->buttons[i] == focus) state->show(i);
            }
        }
        return false;
    };
    return screen;
}

} // namespace obskur
