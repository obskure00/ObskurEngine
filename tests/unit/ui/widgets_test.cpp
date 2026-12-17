// The widget toolkit (roadmap M9.5, ARCHITECTURE.md §12, D20): whole-pixel layout, focus through
// a grid and nested tabs with synthetic input, scrolling lists, the screen and modal stack, the
// mouse, themes and held-direction repeat. Headless: no window, no GL.

#include "ui/screen.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <string>

namespace {

using namespace obskur::ui;

// A theme with a monospace test font (every glyph 3×5, advance 4, line height 7) and no slices.
Theme testTheme() {
    auto font = std::make_shared<Font>();
    font->lineHeight = 7;
    font->base = 5;
    for (char32_t c = 33; c < 127; ++c) font->glyphs[c] = {.src = {0, 0, 3, 5}, .advance = 4};
    font->glyphs[U' '] = {.advance = 4};
    std::string error;
    auto theme = parseTheme(R"({"padding": 2, "gap": 1,
        "sounds": {"move": "ui/move.wav", "confirm": "ui/ok.wav", "cancel": "ui/back.wav"}})",
                            &error);
    REQUIRE_MESSAGE(theme.has_value(), error);
    resolveTheme(*theme, [](const std::string&) { return kWhiteTexture; }, {.font = font});
    return *theme;
}

const Rect kView{.size = {240, 135}};

void press(UiStack& stack, const Theme& theme, Dir d, int times = 1) {
    for (int i = 0; i < times; ++i) stack.update(UiInput::press(d), theme, kView);
}
void confirm(UiStack& stack, const Theme& theme) {
    UiInput in;
    in.confirm = true;
    stack.update(in, theme, kView);
}
std::string focusId(UiStack& stack) {
    return stack.top() && stack.top()->focus() ? stack.top()->focus()->id() : std::string{};
}

} // namespace

TEST_CASE("widgets: containers lay out in whole pixels") {
    const Theme theme = testTheme();
    Container root("root", Flow::Vertical);
    root.background = "panel"; // padding 2 with a background
    auto& title = root.add<Label>("title", "Menu");
    auto& row = root.add<Container>("row", Flow::Horizontal);
    row.add<Button>("a", "A");
    row.add<Button>("bb", "BB");
    // Buttons: text + 2·padding wide, line height + padding high.
    CHECK(row.children()[0]->measure(theme) == glm::ivec2{7, 9});
    CHECK(row.children()[1]->measure(theme) == glm::ivec2{11, 9});
    CHECK(row.measure(theme) == glm::ivec2{19, 9});
    CHECK(root.measure(theme) == glm::ivec2{23, 21});
    root.layout({.pos = {10, 10}, .size = root.measure(theme)}, theme);
    CHECK(title.rect() == Rect{.pos = {12, 12}, .size = {15, 7}});
    CHECK(row.rect().pos == glm::ivec2{12, 20});
    CHECK(row.children()[1]->rect().pos == glm::ivec2{20, 20});

    Container grid("grid", Flow::Grid);
    grid.columns = 3;
    for (int i = 0; i < 5; ++i) grid.add<Button>("g" + std::to_string(i), "X");
    CHECK(grid.measure(theme) == glm::ivec2{3 * 7 + 2, 2 * 9 + 1});
    grid.layout({.pos = {0, 0}, .size = grid.measure(theme)}, theme);
    CHECK(grid.children()[4]->rect().pos == glm::ivec2{8, 10});

    DrawList list;
    root.draw(list, theme, nullptr);
    CHECK_FALSE(list.empty());
}

TEST_CASE("widgets: focus moves through a grid with wrapping and explicit neighbours") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& s = stack.push("inventory");
    Container& grid = s.root().add<Container>("grid", Flow::Grid);
    grid.columns = 4;
    for (int i = 0; i < 12; ++i) grid.add<Button>("slot" + std::to_string(i), "@");
    stack.update({}, theme, kView);
    CHECK(focusId(stack) == "slot0"); // the first focusable

    press(stack, theme, Dir::Right, 3);
    CHECK(focusId(stack) == "slot3");
    press(stack, theme, Dir::Right); // wraps along the row
    CHECK(focusId(stack) == "slot0");
    press(stack, theme, Dir::Left);
    CHECK(focusId(stack) == "slot3");
    press(stack, theme, Dir::Down, 2);
    CHECK(focusId(stack) == "slot11");
    press(stack, theme, Dir::Down); // wraps down the column
    CHECK(focusId(stack) == "slot3");
    CHECK(stack.sounds() == std::vector<std::string>{"ui/move.wav"});

    // Disabled slots are skipped; an explicit neighbour overrides the spatial search.
    grid.find("slot2")->enabled = false;
    press(stack, theme, Dir::Left);
    CHECK(focusId(stack) == "slot1");
    grid.find("slot1")->neighbours[static_cast<std::size_t>(Dir::Down)] = "slot10";
    press(stack, theme, Dir::Down);
    CHECK(focusId(stack) == "slot10");

    bool used = false;
    static_cast<Button*>(grid.find("slot10"))->onClick = [&] { used = true; };
    confirm(stack, theme);
    CHECK(used);
    CHECK(stack.sounds() == std::vector<std::string>{"ui/ok.wav"});
}

TEST_CASE("widgets: focus moves through nested tabs; shoulder input switches the outer tabs") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& s = stack.push("pause");
    Tabs& outer = s.root().add<Tabs>("outer");
    Container& items = outer.addPage("Items", Flow::Grid);
    items.columns = 3;
    for (int i = 0; i < 6; ++i) items.add<Button>("item" + std::to_string(i), "@");
    Container& options = outer.addPage("Options");
    Tabs& inner = options.add<Tabs>("inner");
    Container& audio = inner.addPage("Audio");
    float music = 0.5f;
    audio.add<Slider>("music", "Music", 0.5f, 0.0f, 1.0f, 0.1f, [&](float v) { music = v; });
    audio.add<Slider>("sfx", "Sounds", 0.8f);
    Container& video = inner.addPage("Video");
    bool fullscreen = false;
    video.add<Toggle>("fullscreen", "Fullscreen", false, [&](bool v) { fullscreen = v; });
    video.add<Toggle>("vsync", "VSync", true);

    stack.update({}, theme, kView);
    CHECK(focusId(stack) == "outer.tab0");
    press(stack, theme, Dir::Down); // the item nearest below the header's centre
    CHECK(focusId(stack) == "item1");
    press(stack, theme, Dir::Right);
    CHECK(focusId(stack) == "item2");
    // Only the shown page takes focus: the options page's widgets are out of reach.
    for (Widget* w : s.focusables()) {
        const bool reachable = w->id().starts_with("item") || w->id().starts_with("outer.tab");
        CHECK_MESSAGE(reachable, w->id());
    }

    UiInput next;
    next.tab = 1;
    stack.update(next, theme, kView);
    CHECK(outer.active() == 1);
    CHECK(focusId(stack) == "outer.tab1");
    press(stack, theme, Dir::Down); // the nearest inner header, which shows its page
    CHECK(focusId(stack) == "inner.tab1");
    CHECK(inner.active() == 1);
    press(stack, theme, Dir::Down);
    CHECK(focusId(stack) == "fullscreen");
    confirm(stack, theme);
    CHECK(fullscreen);
    press(stack, theme, Dir::Down);
    CHECK(focusId(stack) == "vsync");
    press(stack, theme, Dir::Up, 2);
    press(stack, theme, Dir::Left);
    CHECK(focusId(stack) == "inner.tab0");
    CHECK(inner.active() == 0);
    press(stack, theme, Dir::Down);
    CHECK(focusId(stack) == "music");
    press(stack, theme, Dir::Right, 2); // a slider uses left and right
    CHECK(music == doctest::Approx(0.7f));
    CHECK(focusId(stack) == "music");
    press(stack, theme, Dir::Up); // the header nearest above the slider's centre
    CHECK(focusId(stack) == "inner.tab1");
    press(stack, theme, Dir::Up);
    CHECK(focusId(stack) == "outer.tab1");
    press(stack, theme, Dir::Left);
    CHECK(focusId(stack) == "outer.tab0");
    // Focusing a header selects its page; the previous shoulder press wraps.
    UiInput prev;
    prev.tab = -1;
    stack.update(prev, theme, kView);
    CHECK(outer.active() == 1);
    stack.update(prev, theme, kView);
    CHECK(outer.active() == 0);
    // Focusing a widget on a hidden page shows it.
    s.setFocus("vsync");
    CHECK(outer.active() == 1);
    CHECK(inner.active() == 1);
}

TEST_CASE("widgets: a scroll view keeps the focused item in view") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& s = stack.push("save");
    ScrollView& list = s.root().add<ScrollView>("slots");
    list.size = {60, 4 * 9 + 3}; // four 9-pixel items with 1-pixel gaps
    for (int i = 0; i < 10; ++i) list.add<Button>("slot" + std::to_string(i), "Slot");
    stack.update({}, theme, kView);
    CHECK(list.scroll == 0);
    press(stack, theme, Dir::Down, 3);
    CHECK(focusId(stack) == "slot3");
    CHECK(list.scroll == 0);
    press(stack, theme, Dir::Down, 3);
    CHECK(focusId(stack) == "slot6");
    CHECK(list.scroll == 30); // slot 6's bottom (6·10 + 9) at the viewport's bottom (39)
    const Rect& r = list.find("slot6")->rect();
    CHECK(r.bottom() == list.rect().bottom());
    DrawList drawn;
    list.draw(drawn, theme, s.focus());
    press(stack, theme, Dir::Up, 6);
    CHECK(focusId(stack) == "slot0");
    CHECK(list.scroll == 0);
    press(stack, theme, Dir::Up); // wraps to the last item
    CHECK(focusId(stack) == "slot9");
    CHECK(list.scroll == list.contentHeight() - 39);
}

TEST_CASE("widgets: screens, modals, cancel and remembered focus") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& menu = stack.push("menu");
    menu.closeOnCancel = false;
    menu.root().add<Button>("play", "Play");
    auto& quit = menu.root().add<Button>("quit", "Quit");
    bool askQuit = false;
    quit.onClick = [&] { askQuit = true; };
    stack.update({}, theme, kView);
    press(stack, theme, Dir::Down);
    confirm(stack, theme);
    REQUIRE(askQuit);

    Screen& modal = stack.push("confirm");
    modal.modal = true;
    modal.pausesWorld = true;
    modal.root().background = "modal";
    modal.root().add<Label>("ask", "Quit?");
    modal.root().add<Button>("no", "No");
    stack.update({}, theme, kView);
    CHECK(stack.worldPaused());
    CHECK(focusId(stack) == "no");
    DrawList list;
    stack.draw(list, theme);
    // Both screens draw, with the dim between them over the whole view.
    bool dimmed = false;
    for (const Quad& q : list.quads()) dimmed |= q.dst == glm::ivec4{0, 0, 240, 135};
    CHECK(dimmed);

    UiInput cancel;
    cancel.cancel = true;
    stack.update(cancel, theme, kView);
    CHECK(stack.size() == 1);
    CHECK(stack.sounds() == std::vector<std::string>{"ui/back.wav"});
    CHECK_FALSE(stack.worldPaused());
    CHECK(focusId(stack) == "quit"); // remembered
    stack.update(cancel, theme, kView); // the root menu stays
    CHECK(stack.size() == 1);
}

TEST_CASE("widgets: the mouse focuses by hovering and activates by clicking") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& s = stack.push("options");
    float volume = 0.0f;
    auto& slider = s.root().add<Slider>("volume", "Vol", 0.0f, 0.0f, 1.0f, 0.25f,
                                        [&](float v) { volume = v; });
    slider.trackWidth = 41;
    auto& toggle = s.root().add<Toggle>("mute", "Mute");
    stack.update({}, theme, kView);
    UiInput hover;
    hover.mouse = toggle.rect().pos + glm::ivec2{1, 1};
    stack.update(hover, theme, kView);
    CHECK(focusId(stack) == "mute");
    hover.click = true;
    stack.update(hover, theme, kView);
    CHECK(toggle.value);
    // A click on the slider's track sets the value at that point, snapped to its step.
    const Rect track = slider.track();
    UiInput click;
    click.mouse = track.pos + glm::ivec2{30, 1};
    click.click = true;
    stack.update(click, theme, kView);
    CHECK(focusId(stack) == "volume");
    CHECK(volume == doctest::Approx(0.75f));
}

TEST_CASE("widgets: themes parse colours, slices, icons and sounds") {
    std::string error;
    const auto theme = parseTheme(R"({"image": "t.png", "colours": {"text": "#102030",
        "dim": "#00000080"}, "slices": {"button": {"src": [1, 2, 7, 7], "border": [2, 2, 2, 2]},
        "panel": {"src": [0, 0, 9, 9], "image": "p.png", "centre": false}},
        "icons": {"check.on": [7, 9, 7, 7]}, "sounds": {"move": "m.wav"}})",
                                  &error);
    REQUIRE_MESSAGE(theme.has_value(), error);
    CHECK(theme->colour("text") == Colour{16, 32, 48, 255});
    CHECK(theme->colour("dim") == Colour{0, 0, 0, 128});
    CHECK(theme->colour("nope", {1, 2, 3, 4}) == Colour{1, 2, 3, 4});
    REQUIRE(theme->slice("button") != nullptr);
    CHECK(theme->slice("button")->slice.border.left == 2);
    CHECK_FALSE(theme->slice("panel")->slice.centre);
    CHECK(theme->icon("check.on")->src == glm::ivec4{7, 9, 7, 7});
    Theme resolved = *theme;
    std::vector<std::string> loaded;
    resolveTheme(resolved,
                 [&](const std::string& path) {
                     loaded.push_back(path);
                     return TextureId(loaded.size());
                 },
                 {});
    CHECK(loaded.size() == 2); // t.png once, p.png once
    CHECK(resolved.slice("button")->texture == resolved.icon("check.on")->texture);
    CHECK(resolved.slice("panel")->texture != resolved.slice("button")->texture);

    CHECK_FALSE(parseTheme(R"({"colours": {"text": "red"}})", &error).has_value());
    CHECK(error.find("text") != std::string::npos);
    CHECK_FALSE(parseTheme(R"({"slices": {"button": {"border": [1, 1, 1, 1]}}})", &error));
}

TEST_CASE("widgets: held directions repeat after a delay") {
    NavRepeat repeat{.delay = 0.3f, .rate = 0.1f};
    const std::array<bool, 4> down{false, true, false, false};
    int fired = 0;
    // 60 steps of 1/60 s held: at 0, 0.3, 0.4, ... 0.9 → 1 + 7 presses... within one second.
    for (int i = 0; i < 60; ++i) fired += repeat.step(down, 1.0f / 60.0f)[1] ? 1 : 0;
    CHECK(fired == 8);
    CHECK_FALSE(repeat.step({}, 1.0f / 60.0f)[1]);
    CHECK(repeat.step(down, 1.0f / 60.0f)[1]); // a fresh press fires at once
}

TEST_CASE("ui stack: close removes a screen wherever it is, later when inside an update") {
    const Theme theme = testTheme();
    UiStack stack;
    Screen& a = stack.push("a");
    Screen& b = stack.push("b");
    Screen& c = stack.push("c");
    CHECK(stack.contains(&b));
    stack.close(&b); // outside an update: now
    CHECK_FALSE(stack.contains(&b));
    CHECK(stack.size() == 2);
    CHECK(stack.top() == &c);

    // From the top screen's onUpdate: at the end of that update.
    bool stillThere = false;
    c.onUpdate = [&] {
        stack.close(&a);
        stillThere = stack.contains(&a);
        return true;
    };
    stack.update(UiInput{}, theme, kView);
    CHECK(stillThere);
    CHECK(stack.size() == 1);
    CHECK(stack.top() == &c);
    stack.close(nullptr); // not in the stack: nothing
    CHECK(stack.size() == 1);
}
