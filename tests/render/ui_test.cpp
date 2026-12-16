// The game UI target (roadmap M9.3, ARCHITECTURE.md §12, §9.12): the draw list is drawn into a
// low-resolution UI target, unlit and on whole pixels, and laid over the window at the world's
// integer scale without the smooth camera's offset, so it stays pixel-locked while the world
// scrolls by fractions of a texel.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/camera.hpp"
#include "ui/draw_list.hpp"
#include "ui/rich_text.hpp"
#include "ui/screen.hpp"

#include <doctest/doctest.h>

#include <cstdlib>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>

namespace {

using obskur::CameraMode;
using obskur::Engine;
using obskur::ScaleMode;
using obskur::assets::Image;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;
namespace ui = obskur::ui;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kPanelEdge{214, 182, 120, 255};
constexpr glm::u8vec4 kPanelRim{92, 64, 48, 255};
constexpr glm::u8vec4 kPanelFill{36, 30, 52, 230};

void requireGolden(const char* name, const Image& image) {
    const auto result =
        obskur::test::checkGolden(name, image, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

void mountAssets(Engine& engine) {
    REQUIRE(engine.assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
}

// A 9×9 panel: a light 1-pixel edge with notched corners, a dark rim, a translucent centre.
Image panelImage() {
    Image img(9, 9, kPanelFill);
    for (int i = 0; i < 9; ++i) {
        for (const glm::ivec2 p :
             {glm::ivec2{i, 0}, glm::ivec2{i, 8}, glm::ivec2{0, i}, glm::ivec2{8, i}}) {
            img.set(p.x, p.y, kPanelEdge);
        }
        for (const glm::ivec2 p :
             {glm::ivec2{i, 1}, glm::ivec2{i, 7}, glm::ivec2{1, i}, glm::ivec2{7, i}}) {
            if (i >= 1 && i <= 7) img.set(p.x, p.y, kPanelRim);
        }
    }
    for (const glm::ivec2 c :
         {glm::ivec2{0, 0}, glm::ivec2{8, 0}, glm::ivec2{0, 8}, glm::ivec2{8, 8}}) {
        img.set(c.x, c.y, {0, 0, 0, 0});
    }
    return img;
}

// A 7×7 heart icon.
Image heartImage() {
    const char* rows[] = {".##.##.", "#######", "#######", "#######",
                          ".#####.", "..###..", "...#..."};
    Image img(7, 7);
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 7; ++x) {
            if (rows[y][x] == '#') img.set(x, y, {210, 64, 72, 255});
        }
    }
    return img;
}

// A small HUD: a dialogue panel with two lines of text, a health bar with a heart icon, and a
// title anchored at the top.
void buildHud(Engine& engine) {
    const ui::FontFace font = engine.defaultUiFont();
    REQUIRE(font);
    const ui::TextureId panel = engine.uiTexture(panelImage());
    const ui::TextureId heart = engine.uiTexture(heartImage());
    const glm::ivec2 view = engine.outputLayout().targetSize;
    const ui::Rect screen{.size = view};
    ui::DrawList& list = engine.ui();
    list.clear();

    const ui::Rect box =
        ui::anchored(screen, {view.x - 16, 34}, ui::Anchor::Bottom, ui::Margin::all(6));
    list.nineSlice(panel, {.src = {0, 0, 9, 9}, .border = ui::Margin::all(3)}, box);
    ui::Stack lines(ui::inset(box, ui::Margin::symmetric(7, 6)), ui::Axis::Vertical, 1);
    list.text(font, lines.next({0, font.font->lineHeight}).pos, "The gate is shut. Try the",
              {236, 228, 206, 255});
    list.text(font, lines.next({0, font.font->lineHeight}).pos, "Tower key, or wait for dawn.",
              {236, 228, 206, 255});

    list.icon(heart, {0, 0, 7, 7}, {6, 6});
    list.frame({.pos = {15, 6}, .size = {52, 7}}, {20, 16, 28, 255});
    list.bar({.pos = {16, 7}, .size = {50, 5}}, 0.7f, {210, 64, 72, 255}, {60, 30, 40, 255});
    list.text(font, ui::inset(screen, ui::Margin::all(5)), ui::Anchor::TopRight, "ObskurEngine",
              {214, 182, 120, 255});
}

} // namespace

TEST_CASE("golden: the UI target holds panels, text, bars and icons on whole pixels") {
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {480, 270},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    mountAssets(*engine);
    buildHud(*engine);
    REQUIRE(engine->step(1));
    const Image& ui = engine->lastUi();
    REQUIRE(ui.width == 240);
    REQUIRE(ui.height == 135);
    requireGolden("ui_hud", ui);

    // Corners copy their texels exactly, and nothing outside the drawn quads is touched.
    const ui::Rect box =
        ui::anchored({.size = {240, 135}}, {224, 34}, ui::Anchor::Bottom, ui::Margin::all(6));
    CHECK(ui.at(box.pos.x + 1, box.pos.y) == kPanelEdge);
    CHECK(ui.at(box.pos.x + 1, box.pos.y + 1) == kPanelRim);
    CHECK(ui.at(box.pos.x, box.pos.y) == glm::u8vec4{0, 0, 0, 0});
    CHECK(ui.at(120, 60) == glm::u8vec4{0, 0, 0, 0});
    // The bar fills 35 of 50 pixels.
    CHECK(ui.at(16 + 34, 9) == glm::u8vec4{210, 64, 72, 255});
    CHECK(ui.at(16 + 35, 9) == glm::u8vec4{60, 30, 40, 255});

    // The window shows the UI over the world at the integer scale: each UI pixel is a 2×2
    // block, and the translucent panel centre blends over the clear colour.
    const Image& frame = engine->lastFrame();
    const auto& layout = engine->outputLayout();
    REQUIRE(layout.integerScale == 2);
    const glm::ivec2 corner = layout.dest.pos + (box.pos + glm::ivec2{1, 0}) * 2;
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) CHECK(frame.at(corner.x + dx, corner.y + dy) == kPanelEdge);
    }
    const glm::u8vec4 centre =
        frame.at(layout.dest.pos.x + (box.pos.x + 20) * 2, layout.dest.pos.y + (box.pos.y + 4) * 2);
    // 230/255 of the fill over dusk violet.
    const auto blend = [](int src, int dst) { return (src * 230 + dst * 25 + 127) / 255; };
    CHECK(std::abs(int(centre.r) - blend(36, 28)) <= 1);
    CHECK(std::abs(int(centre.b) - blend(52, 41)) <= 1);
}

TEST_CASE("the UI stays pixel-locked while the smooth camera scrolls the world") {
    // A 160×90 view in a 640×360 window: 4×. A quarter-texel camera move shifts the world by
    // one window pixel; the UI must not move at all.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {640, 360},
                                                    .resolution = {160, 90},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    mountAssets(*engine);
    // World content: a checker of debug rectangles, so a moving world is visible.
    for (int y = -8; y < 120; y += 8) {
        for (int x = -8; x < 200; x += 8) {
            if (((x + y) / 8) % 2 == 0) {
                engine->debugRects().push_back(
                    {.pos = {x, y}, .size = {8, 8}, .color = {0.5f, 0.6f, 0.4f, 1.0f}});
            }
        }
    }
    const ui::FontFace font = engine->defaultUiFont();
    REQUIRE(font);
    const ui::Rect panel{.pos = {4, 4}, .size = {60, 16}};
    engine->ui().rect(panel, {20, 16, 28, 255});
    engine->ui().text(font, {7, 7}, "Pixel lock", {236, 228, 206, 255});
    engine->camera().mode = CameraMode::Smooth;

    const auto layout = [&] { return engine->outputLayout(); };
    const auto uiBlock = [&](const Image& frame) {
        const glm::ivec2 o = layout().dest.pos + panel.pos * 4;
        Image block(panel.size.x * 4, panel.size.y * 4);
        for (int y = 0; y < block.height; ++y) {
            for (int x = 0; x < block.width; ++x) block.set(x, y, frame.at(o.x + x, o.y + y));
        }
        return block;
    };

    obskur::test::setCameraTopLeft(*engine, {10.0f, 5.0f});
    REQUIRE(engine->step(1));
    REQUIRE(layout().integerScale == 4);
    const Image base = uiBlock(engine->lastFrame());
    const Image worldBase = engine->lastFrame();
    // The panel's pixels are the UI's colour in exact 4×4 blocks.
    CHECK(base.at(0, 0) == glm::u8vec4{20, 16, 28, 255});
    CHECK(base.at(3, 3) == glm::u8vec4{20, 16, 28, 255});
    for (int i = 1; i < 4; ++i) {
        obskur::test::setCameraTopLeft(*engine,
                                       {10.0f + 0.25f * float(i), 5.0f + 0.25f * float(i)});
        REQUIRE(engine->step(1));
        CHECK_MESSAGE(uiBlock(engine->lastFrame()) == base, "the UI moved at shift " << i);
        CHECK_MESSAGE(engine->lastFrame() != worldBase, "the world did not move at shift " << i);
    }
}

TEST_CASE("golden: rich text revealed by the typewriter at fixed steps") {
    // M9.4: a dialogue box with coloured names, a waving word and an inline icon, typed out at
    // 30 characters a second. The frames at steps 40 and 240 are goldens; the wave and the
    // reveal depend only on the step count.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {240, 135},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    mountAssets(*engine);
    const ui::FontFace font = engine->defaultUiFont();
    REQUIRE(font);
    const ui::TextureId panel = engine->uiTexture(panelImage());
    const ui::IconSet icons{
        {"heart", {.texture = engine->uiTexture(heartImage()), .src = {0, 0, 7, 7}}}};
    const ui::RichText text = ui::parseRichText(
        "[c=#d6b678]Mira:[/c] The [wave=2]river[/wave] spirit took my [icon=heart] and "
        "[c=#d24048]won't give it back[/c].[pause=400] Help me?",
        {236, 228, 206, 255});
    const ui::Rect box =
        ui::anchored({.size = {240, 135}}, {224, 44}, ui::Anchor::Bottom, ui::Margin::all(6));
    const ui::RichLayout layout = ui::layoutRichText(
        font, icons, text, ui::inset(box, ui::Margin::symmetric(7, 6)).pos, box.size.x - 14);
    CHECK(layout.lines == 2);

    ui::Typewriter typewriter({.charsPerSecond = 30.0f});
    typewriter.start(text);
    std::size_t events = 0;
    for (int step = 1; step <= 240; ++step) {
        events += typewriter.update(1.0f / 60.0f).size();
        ui::DrawList& list = engine->ui();
        list.clear();
        list.nineSlice(panel, {.src = {0, 0, 9, 9}, .border = ui::Margin::all(3)}, box);
        ui::drawRichText(list, layout, typewriter.visible(), float(step) / 60.0f);
        REQUIRE(engine->step(1));
        if (step == 40) {
            CHECK(typewriter.visible() == 17); // 20 at 30/s, less the pause after "Mira:"
            requireGolden("ui_typewriter_40", engine->lastUi());
        }
    }
    CHECK(typewriter.done());
    CHECK(events == text.chars.size());
    requireGolden("ui_typewriter_240", engine->lastUi());
}

TEST_CASE("golden: a themed options menu with tabs, sliders, toggles and a modal") {
    // M9.5: the stock theme (assets/ui/theme.json) on a menu built with the toolkit, focus moved
    // by synthetic input, then a confirm dialog pushed over it.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {240, 135},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    mountAssets(*engine);
    const auto theme = engine->loadUiTheme(Engine::kDefaultUiTheme);
    REQUIRE(theme.has_value());
    REQUIRE(theme->font);
    REQUIRE(theme->slice("button.focused") != nullptr);

    ui::UiStack stack;
    ui::Screen& options = stack.push("options");
    options.root().background = "panel";
    options.root().add<ui::Label>("title", "Options").colour = "title";
    ui::Tabs& tabs = options.root().add<ui::Tabs>("tabs");
    ui::Container& sound = tabs.addPage("Sound");
    sound.stretch = true;
    sound.add<ui::Slider>("music", "Music", 0.6f).trackWidth = 50;
    sound.add<ui::Slider>("effects", "Effects", 0.8f).trackWidth = 50;
    sound.add<ui::Toggle>("subtitles", "Subtitles", true);
    ui::Container& video = tabs.addPage("Video");
    video.add<ui::Toggle>("fullscreen", "Fullscreen");
    ui::Container& buttons = options.root().add<ui::Container>("buttons", ui::Flow::Horizontal);
    buttons.add<ui::Button>("back", "Back");
    buttons.add<ui::Button>("defaults", "Defaults").enabled = false;

    const ui::Rect view{.size = {240, 135}};
    const auto run = [&](const ui::UiInput& in) {
        stack.update(in, *theme, view);
        engine->ui().clear();
        stack.draw(engine->ui(), *theme);
        REQUIRE(engine->step(1));
    };
    run({});
    run(ui::UiInput::press(ui::Dir::Down)); // Sound header → Music
    run(ui::UiInput::press(ui::Dir::Down)); // → Effects
    run(ui::UiInput::press(ui::Dir::Left)); // Effects 0.8 → 0.7
    CHECK(stack.top()->focus()->id() == "effects");
    CHECK(static_cast<ui::Slider*>(options.root().find("effects"))->value == doctest::Approx(0.7f));
    requireGolden("ui_menu", engine->lastUi());

    ui::Screen& ask = stack.push("ask");
    ask.modal = true;
    ask.root().background = "modal";
    ask.root().align = ui::Align::Centre;
    ask.root().add<ui::Label>("question", "Discard changes?");
    ui::Container& choice = ask.root().add<ui::Container>("choice", ui::Flow::Horizontal);
    choice.add<ui::Button>("yes", "Yes");
    choice.add<ui::Button>("no", "No");
    run({});
    run(ui::UiInput::press(ui::Dir::Right));
    CHECK(stack.top()->focus()->id() == "no");
    requireGolden("ui_menu_modal", engine->lastUi());
}
