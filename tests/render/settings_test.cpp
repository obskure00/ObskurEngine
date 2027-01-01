// Settings, rebinding and the stock options screen (roadmap M9.7, ARCHITECTURE.md §7.6, §16):
// the settings JSON, the options screen driven with a gamepad only, and a rebinding that
// survives a restart (a second Engine on the same preference path).

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "app/options_screen.hpp"
#include "app/settings.hpp"
#include "core/local_file.hpp"
#include "sim/input/rebind.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>

namespace {

using obskur::Engine;
using obskur::ScaleMode;
using obskur::Settings;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;
namespace input = obskur::input;
namespace ui = obskur::ui;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

// SDL gamepad buttons.
constexpr std::uint16_t kSouth = 0;
constexpr std::uint16_t kEast = 1;
constexpr std::uint16_t kWest = 2;
constexpr std::uint16_t kRightShoulder = 10;
constexpr std::uint16_t kDpadDown = 12;
constexpr std::uint16_t kDpadLeft = 13;

void requireGolden(const char* name, const obskur::assets::Image& image) {
    const auto result =
        obskur::test::checkGolden(name, image, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

std::unique_ptr<Engine> makeEngine(const std::string& prefPath) {
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {240, 135},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox,
                                                    .prefPath = prefPath});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    return engine;
}

void pad(Engine& engine, std::uint16_t button) {
    engine.inputDevices().gamepadButton(button, true);
    REQUIRE(engine.step(1));
    engine.inputDevices().gamepadButton(button, false);
    REQUIRE(engine.step(1));
}

std::string freshFolder(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / name;
    std::filesystem::remove_all(dir);
    return dir.string();
}

input::Source src(const char* name) {
    return input::parseSource(name).value();
}

} // namespace

TEST_CASE("settings round-trip through JSON; missing fields keep defaults") {
    Settings s;
    s.uiScale = 3;
    s.uiSafeInset = 7;
    s.masterVolume = 0.5f;
    s.musicVolume = 0.25f;
    s.scaleMode = ScaleMode::Fit;
    s.fullscreen = true;
    s.vsync = false;
    s.highContrast = s.numberedSlots = s.subtitles = true;
    s.reducedMotion = true;
    s.impactSounds = false;
    s.vibration = true;
    s.flashIntensity = 0.25f;
    const auto back = obskur::settingsFromJson(obskur::settingsToJson(s));
    REQUIRE(back);
    CHECK(*back == s);

    const auto partial = obskur::settingsFromJson(R"({"audio": {"sfx": 3.0}})");
    REQUIRE(partial);
    CHECK(partial->sfxVolume == 1.0f); // clamped
    CHECK(partial->musicVolume == Settings{}.musicVolume);

    std::string error;
    CHECK_FALSE(obskur::settingsFromJson("[1, 2]", &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(obskur::settingsFromJson(R"({"video": {"vsync": "yes"}})"));
    CHECK_FALSE(obskur::settingsFromJson("{not json"));
    CHECK(partial->uiScale == 0);
    CHECK(partial->uiSafeInset == 0);
    for (const auto* invalid :
         {R"({"video":{"uiScale":-1}})", R"({"video":{"uiScale":9}})",
          R"({"video":{"uiScale":true}})", R"({"video":{"uiScale":2.5}})",
          R"({"video":{"uiSafeInset":"2"}})", R"({"video":{"uiSafeInset":33}})",
          R"({"video":{"uiSafeInset":18446744073709551615}})"}) {
        error.clear();
        CHECK_FALSE(obskur::settingsFromJson(invalid, &error));
        CHECK_FALSE(error.empty());
    }
    CHECK_FALSE(partial->highContrast);
    CHECK_FALSE(partial->numberedSlots);
    CHECK_FALSE(partial->subtitles);
    for (const auto* bad : {R"({"accessibility":null})", R"({"accessibility":{"highContrast":1}})",
                            R"({"accessibility":{"numberedSlots":"yes"}})",
                            R"({"accessibility":{"subtitles":[]}})"}) {
        error.clear();
        CHECK_FALSE(obskur::settingsFromJson(bad, &error));
        CHECK_FALSE(error.empty());
    }
    CHECK_FALSE(partial->reducedMotion);
    CHECK(partial->impactSounds);
    CHECK_FALSE(partial->vibration);
    CHECK(partial->flashIntensity == 1.0f);
    for (const auto* bad :
         {R"({"combat": 1})", R"({"combat":{"flashIntensity":null}})",
          R"({"combat":{"impactSounds":1}})", R"({"combat":{"reducedMotion":"false"}})",
          R"({"combat":{"vibration":0}})"}) {
        error.clear();
        CHECK_FALSE(obskur::settingsFromJson(bad, &error));
        CHECK_FALSE(error.empty());
    }
    auto high = obskur::settingsFromJson(R"({"combat":{"flashIntensity":2}})");
    auto low = obskur::settingsFromJson(R"({"combat":{"flashIntensity":-1}})");
    REQUIRE(high);
    REQUIRE(low);
    CHECK(high->flashIntensity == 1);
    CHECK(low->flashIntensity == 0);
}

TEST_CASE("hidden engines without a preference path keep settings in memory") {
    auto engine = makeEngine("");
    CHECK(engine->prefPath().empty());
    CHECK_FALSE(engine->saveSettings());
}

TEST_CASE("An unsupported key leaves custom controls intact through an options restart") {
    const std::string folder = freshFolder("options_unsupported");
    auto controls = input::defaultBindings();
    REQUIRE(input::rebind(controls, "jump", src("key:P"), {}).result == input::RebindResult::Bound);
    {
        auto engine = makeEngine(folder);
        engine->setBindings(controls);
        REQUIRE(engine->saveSettings());
        auto& options = obskur::pushOptionsScreen(*engine, {});
        REQUIRE(engine->step(1));
        pad(*engine, kRightShoulder);
        pad(*engine, kRightShoulder);
        for (int i = 0; i < 5; ++i) pad(*engine, kDpadDown);
        REQUIRE(options.focus() != nullptr);
        REQUIRE(options.focus()->id() == "options.slot.jump");
        pad(*engine, kSouth);
        REQUIRE(engine->uiStack().size() == 2);
        engine->inputDevices().keyDown(78); // Page Down
        REQUIRE(engine->step(1));
        engine->inputDevices().keyUp(78);
        REQUIRE(engine->step(1));
        REQUIRE(engine->uiStack().top() == &options);
        auto* status = dynamic_cast<ui::Label*>(options.root().find("options.status"));
        REQUIRE(status != nullptr);
        CHECK(status->text() == "Control unavailable. Binding unchanged.");
        CHECK(engine->bindings().toJson() == controls.toJson());
        CHECK(engine->scene().input().bindings().toJson() == controls.toJson());
        pad(*engine, kEast);
        REQUIRE(engine->uiStack().empty());
    }
    auto restarted = makeEngine(folder);
    CHECK(restarted->bindings().toJson() == controls.toJson());
}

TEST_CASE("the options screen works with a gamepad only, and a rebinding survives a restart") {
    const std::string folder = freshFolder("options_restart");
    {
        auto engine = makeEngine(folder);
        CHECK_FALSE(engine->prefPath().empty());
        CHECK(engine->bindings().toJson() == input::defaultBindings().toJson());

        bool closed = false;
        obskur::pushOptionsScreen(*engine, {.onClose = [&] { closed = true; }});
        REQUIRE(engine->step(1));
        ui::Screen* options = engine->uiStack().top();
        REQUIRE(options != nullptr);
        CHECK(engine->worldPaused());
        REQUIRE(options->focus() != nullptr);
        CHECK(options->focus()->id() == "options.tabs.tab0");

        // Sound: the master slider goes down a step.
        pad(*engine, kDpadDown);
        CHECK(options->focus()->id() == "options.master");
        pad(*engine, kDpadLeft);
        CHECK(engine->settings().masterVolume == doctest::Approx(0.9f));

        // Controls: the shoulder button moves two tabs on; down to Jump; South asks; West binds.
        pad(*engine, kRightShoulder);
        pad(*engine, kRightShoulder);
        CHECK(options->focus()->id() == "options.tabs.tab2");
        for (int i = 0; i < 5; ++i) pad(*engine, kDpadDown);
        CHECK(options->focus()->id() == "options.slot.jump");
        pad(*engine, kSouth);
        REQUIRE(engine->uiStack().size() == 2);
        CHECK(engine->uiStack().top()->name() == "rebind");
        REQUIRE(engine->step(10)); // the prompt waits
        CHECK(engine->uiStack().size() == 2);
        pad(*engine, kWest);
        CHECK(engine->uiStack().size() == 1);
        CHECK(input::slotControl(engine->bindings(), "jump", input::ControlKind::Gamepad) ==
              src("pad:West"));
        CHECK(input::slotControl(engine->bindings(), "interact", input::ControlKind::Gamepad) ==
              src("pad:South")); // swapped
        CHECK(engine->scene().input().bindings().toJson() == engine->bindings().toJson());
        REQUIRE(engine->step(1));
        requireGolden("options_controls", engine->lastFrame());

        // East closes and saves.
        pad(*engine, kEast);
        CHECK(closed);
        CHECK(engine->uiStack().empty());
        CHECK(std::filesystem::exists(std::filesystem::path(folder) / "bindings.json"));
        CHECK(std::filesystem::exists(std::filesystem::path(folder) / "settings.json"));
    }
    {
        auto engine = makeEngine(folder); // the restart
        CHECK(input::slotControl(engine->bindings(), "jump", input::ControlKind::Gamepad) ==
              src("pad:West"));
        CHECK(input::slotControl(engine->scene().input().bindings(), "jump",
                                 input::ControlKind::Gamepad) == src("pad:West"));
        CHECK(engine->settings().masterVolume == doctest::Approx(0.9f));
        // The rebinding drives the game: West jumps now.
        engine->inputDevices().gamepadButton(kWest, true);
        REQUIRE(engine->step(1));
        CHECK(engine->scene().input().pressed("jump"));
        engine->inputDevices().gamepadButton(kWest, false);
    }
    {
        // A broken file is ignored with a warning; the defaults stay.
        std::ofstream(std::filesystem::path(folder) / "bindings.json") << "{ broken";
        auto engine = makeEngine(folder);
        CHECK(engine->bindings().toJson() == input::defaultBindings().toJson());
        CHECK(engine->settings().masterVolume == doctest::Approx(0.9f));
    }
}

TEST_CASE("the options screen switches the language live, with the locale's font") {
    const std::string folder = freshFolder("options_language");
    {
        auto engine = makeEngine(folder);
        CHECK(engine->strings().locales() == std::vector<std::string>{"en", "de"});
        CHECK(engine->strings().locale() == "en");
        CHECK(obskur::tr("options.title") == "Options");

        obskur::pushOptionsScreen(*engine);
        REQUIRE(engine->step(1));
        ui::Screen* options = engine->uiStack().top();
        REQUIRE(options != nullptr);
        const auto english = engine->lastFrame();
        // The stock font has no umlauts; the German locale names a font that has them.
        REQUIRE(engine->uiTheme() != nullptr);
        CHECK(
            ui::missingGlyphs(*engine->uiTheme()->font.font, obskur::tr("options.menus")).empty());
        CHECK(ui::missingGlyphs(*engine->uiTheme()->font.font, "Menüs") == U"ü");

        // Language is the fourth tab: its second button is Deutsch.
        for (int i = 0; i < 3; ++i) pad(*engine, kRightShoulder);
        CHECK(options->focus()->id() == "options.tabs.tab3");
        pad(*engine, kDpadDown);
        pad(*engine, kDpadDown);
        REQUIRE(options->focus()->id() == "options.locale.de");
        pad(*engine, kSouth);
        CHECK(engine->strings().locale() == "de");
        CHECK(engine->settings().locale == "de");
        CHECK(obskur::tr("options.title") == "Optionen");
        CHECK(ui::missingGlyphs(*engine->uiTheme()->font.font, "Menüs Zurück").empty());

        // Every label shows German at once: key labels, and the composed ones written again.
        auto* scale = dynamic_cast<ui::Button*>(options->root().find("options.scale"));
        REQUIRE(scale != nullptr);
        CHECK(scale->text.starts_with("Skalierung: "));
        auto* jump = dynamic_cast<ui::Button*>(options->root().find("options.slot.jump"));
        REQUIRE(jump != nullptr);
        CHECK(jump->text.starts_with("Springen"));
        auto* de = dynamic_cast<ui::Button*>(options->root().find("options.locale.de"));
        REQUIRE(de != nullptr);
        CHECK(de->text == "> Deutsch");
        REQUIRE(engine->step(1));
        CHECK(engine->lastFrame().pixels != english.pixels);
        requireGolden("options_language_de", engine->lastFrame());

        pad(*engine, kEast); // closes and saves
    }
    {
        auto engine = makeEngine(folder); // the language survives a restart
        CHECK(engine->settings().locale == "de");
        CHECK(engine->strings().locale() == "de");
        CHECK(obskur::tr("options.back") == "Zurück");
    }
}

TEST_CASE("preferences: unreadable files do not discard the valid sibling") {
    const std::string folder = freshFolder("options_paths");
    const auto root = std::filesystem::path(folder);
    std::filesystem::create_directories(root);
    const auto settings = root / "settings.json";
    const auto bindings = root / "bindings.json";
    SUBCASE("settings directory") {
        REQUIRE(std::filesystem::create_directory(settings));
        auto controls = input::defaultBindings();
        REQUIRE(input::rebind(controls, "jump", src("pad:West"), {}).result ==
                input::RebindResult::Bound);
        std::ofstream(bindings) << controls.toJson();
        auto engine = makeEngine(folder);
        CHECK_FALSE(engine->loadSettings());
        CHECK(engine->settings().masterVolume == 1.f);
        CHECK(input::slotControl(engine->bindings(), "jump", input::ControlKind::Gamepad) ==
              src("pad:West"));
        CHECK_FALSE(engine->saveSettings());
        CHECK(std::filesystem::is_directory(settings));
    }
    SUBCASE("bindings directory") {
        REQUIRE(std::filesystem::create_directory(bindings));
        std::ofstream(settings) << R"({"audio":{"master":0.25}})";
        auto engine = makeEngine(folder);
        CHECK_FALSE(engine->loadSettings());
        CHECK(engine->settings().masterVolume == 0.25f);
        CHECK(engine->bindings().toJson() == input::defaultBindings().toJson());
        CHECK_FALSE(engine->saveSettings());
        CHECK(std::filesystem::is_directory(bindings));
    }
}

TEST_CASE("preferences: a blocked temporary write preserves the previous file and allows retry") {
    const std::string folder = freshFolder("options_temp");
    const auto root = std::filesystem::path(folder);
    auto engine = makeEngine(folder);
    CHECK(engine->loadSettings());
    REQUIRE(engine->saveSettings());
    auto controls = engine->bindings();
    REQUIRE(input::rebind(controls, "jump", src("pad:West"), {}).result ==
            input::RebindResult::Bound);
    const auto change = [&] {
        auto updated = engine->settings();
        updated.masterVolume = 0.25f;
        engine->setSettings(updated);
        engine->setBindings(controls);
    };
    change();
    std::filesystem::path obstacle;
    SUBCASE("settings") {
        obstacle = root / "settings.json.tmp";
        REQUIRE(std::filesystem::create_directory(obstacle));
        CHECK_FALSE(engine->saveSettings());
        REQUIRE(engine->loadSettings());
        CHECK(engine->settings().masterVolume == 1.f);
    }
    SUBCASE("bindings") {
        obstacle = root / "bindings.json.tmp";
        REQUIRE(std::filesystem::create_directory(obstacle));
        CHECK_FALSE(engine->saveSettings());
        REQUIRE(engine->loadSettings());
        CHECK(input::slotControl(engine->bindings(), "jump", input::ControlKind::Gamepad) ==
              src("pad:South"));
    }
    REQUIRE(std::filesystem::remove(obstacle));
    change();
    REQUIRE(engine->saveSettings());
    CHECK_FALSE(std::filesystem::exists(obstacle));
    engine.reset();
    auto restarted = makeEngine(folder);
    CHECK(restarted->settings().masterVolume == 0.25f);
    CHECK(input::slotControl(restarted->bindings(), "jump", input::ControlKind::Gamepad) ==
          src("pad:West"));
}

TEST_CASE("preferences: a directory in place of a slot is not a saved game") {
    const std::string folder = freshFolder("options_slot_paths");
    const auto slot = std::filesystem::path(folder) / "slot1.json";
    REQUIRE(std::filesystem::create_directories(slot));
    auto engine = makeEngine(folder);
    const auto before = engine->world().toJson();
    CHECK_FALSE(engine->loadSlot("slot1"));
    CHECK(engine->world().toJson() == before);
    CHECK_NOTHROW(engine->saveScreen(true));
    CHECK_FALSE(engine->saveSlot("slot1"));
    CHECK(std::filesystem::is_directory(slot));
    CHECK_FALSE(std::filesystem::exists(slot.string() + ".tmp"));
}

TEST_CASE("preferences: local text preserves empty and multi-block files") {
    const auto folder = std::filesystem::path(freshFolder("options_read"));
    REQUIRE(std::filesystem::create_directories(folder));
    const auto file = folder / "data";
    bool missing = false;
    CHECK_FALSE(obskur::readLocalText(file, &missing));
    CHECK(missing);
    CHECK_FALSE(obskur::readLocalText(folder, &missing));
    CHECK_FALSE(missing);
    for (const auto size : {0, 8192, 16385}) {
        std::string expected(static_cast<std::size_t>(size), 'x');
        if (size > 0) expected.back() = 'z';
        std::ofstream(file, std::ios::binary) << expected;
        const auto text = obskur::readLocalText(file, &missing);
        REQUIRE(text);
        CHECK_FALSE(missing);
        CHECK(*text == expected);
    }
}

TEST_CASE("combat feedback options work by gamepad and persist after restart") {
    const auto folder = freshFolder("options_combat");
    {
        auto engine = makeEngine(folder);
        auto& options = obskur::pushOptionsScreen(*engine, {});
        REQUIRE(engine->step(1));
        pad(*engine, kRightShoulder);
        for (int i = 0; i < 4; ++i) pad(*engine, kDpadDown);
        REQUIRE(options.focus());
        REQUIRE(options.focus()->id() == "options.feedback");
        pad(*engine, kSouth);
        REQUIRE(engine->uiStack().size() == 2);
        auto* page = engine->uiStack().top();
        REQUIRE(page->name() == "feedback");
        REQUIRE(page->focus());
        REQUIRE(page->focus()->id() == "feedback.motion");
        for (int i = 0; i < 3; ++i) {
            pad(*engine, kSouth);
            pad(*engine, kDpadDown);
        }
        REQUIRE(page->focus()->id() == "feedback.flash");
        pad(*engine, kDpadLeft);
        pad(*engine, kEast);
        CHECK(engine->uiStack().size() == 1);
        CHECK(engine->worldPaused());
        pad(*engine, kEast);
        CHECK(engine->uiStack().size() == 0);
    }
    auto engine = makeEngine(folder);
    CHECK(engine->settings().reducedMotion);
    CHECK_FALSE(engine->settings().impactSounds);
    CHECK(engine->settings().vibration);
    CHECK(engine->settings().flashIntensity == doctest::Approx(.9f));
}

TEST_CASE("interface size and safe margin work by controller and survive a restart") {
    const auto folder = freshFolder("options_interface");
    {
        auto engine = makeEngine(folder);
        auto& options = obskur::pushOptionsScreen(*engine, {});
        REQUIRE(engine->step(1));
        pad(*engine, kRightShoulder);
        for (int i = 0; i < 5; ++i) pad(*engine, kDpadDown);
        REQUIRE(options.focus());
        REQUIRE(options.focus()->id() == "options.interface");
        pad(*engine, kSouth);
        auto* panel = engine->uiStack().top();
        REQUIRE(panel);
        REQUIRE(panel->name() == "interface");
        REQUIRE(panel->focus());
        CHECK(panel->focus()->id() == "interface.scale");
        pad(*engine, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        pad(*engine, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        pad(*engine, kDpadDown);
        pad(*engine, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        CHECK(engine->settings().uiScale == 2);
        CHECK(engine->settings().uiSafeInset == 1);
        CHECK(engine->uiLayout().integerScale == 1);
        for (auto id : {"interface.contrast", "interface.numbers", "interface.subtitles"}) {
            pad(*engine, kDpadDown);
            REQUIRE(panel->focus());
            REQUIRE(panel->focus()->id() == id);
            pad(*engine, kSouth);
        }
        CHECK(engine->uiTheme()->highContrast);
        REQUIRE(engine->setLocale("de"));
        REQUIRE(engine->step(1));
        auto* scale = dynamic_cast<ui::Slider*>(panel->root().find("interface.scale"));
        auto* margin = dynamic_cast<ui::Slider*>(panel->root().find("interface.inset"));
        REQUIRE(scale);
        REQUIRE(margin);
        CHECK(scale->text == "UI-Faktor: 2");
        CHECK(margin->text == "Rand: 1");
        const auto& box = panel->root().rect();
        CHECK(box.pos.x >= engine->uiSafeArea().pos.x);
        CHECK(box.pos.y >= engine->uiSafeArea().pos.y);
        CHECK(box.right() <= engine->uiSafeArea().right());
        CHECK(box.bottom() <= engine->uiSafeArea().bottom());
        requireGolden("interface_accessibility_de", engine->lastUi());
        pad(*engine, kEast);
        pad(*engine, kEast);
    }
    auto engine = makeEngine(folder);
    CHECK(engine->settings().uiScale == 2);
    CHECK(engine->settings().uiSafeInset == 1);
    CHECK(engine->settings().highContrast);
    CHECK(engine->settings().numberedSlots);
    CHECK(engine->settings().subtitles);
    CHECK(engine->uiTheme()->highContrast);
    auto s = engine->settings();
    s.highContrast = false;
    s.uiScale = 11;
    s.uiSafeInset = -10;
    engine->setSettings(s);
    CHECK_FALSE(engine->uiTheme()->highContrast);
    CHECK(engine->settings().uiScale == 8);
    CHECK(engine->settings().uiSafeInset == 0);
}

TEST_CASE("independent UI pixels reflow a live menu and keep the hit box on the displayed button") {
    glm::ivec2 window{1920, 1080};
    SUBCASE("1080p") {}
    SUBCASE("1440p") {
        window = {2560, 1440};
    }
    SUBCASE("narrow window with letterboxing") {
        window = {683, 501};
    }
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = window,
                                                    .resolution = {320, 180},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    int presses = 0;
    auto& screen = engine->uiStack().push("scale");
    screen.pausesWorld = true;
    screen.anchor = ui::Anchor::BottomRight;
    auto& button = screen.root().add<ui::Button>("open", "Open", [&] { ++presses; });
    engine->camera().position = {112.25f, 93.75f};
    REQUIRE(engine->step(1));
    const auto world = engine->worldLayout();
    const auto camera = engine->cameraView();
    const auto target = engine->lastTargetHash();
    const auto old = button.rect();
    auto s = engine->settings();
    s.uiScale = window.x == 683 ? 1 : 3;
    s.uiSafeInset = 9;
    engine->setSettings(s);
    REQUIRE(engine->step(0)); // no second input event needed for the new layout
    CHECK(engine->worldLayout() == world);
    CHECK(engine->cameraView() == camera);
    CHECK(engine->lastTargetHash() == target);
    CHECK_FALSE(button.rect() == old);
    const auto& layout = engine->uiLayout();
    REQUIRE(layout.integerScale == s.uiScale);
    REQUIRE(engine->lastUi().width == layout.targetSize.x);
    // 2560 / 3 leaves a cropped column on each side of the centred 854-cell grid.
    const int horizontal = window.x == 2560 ? 10 : 9;
    CHECK(engine->uiSafeArea().pos == glm::ivec2{horizontal, 9});
    CHECK(engine->uiSafeArea().right() == layout.targetSize.x - horizontal);
    CHECK(engine->uiSafeArea().bottom() == layout.targetSize.y - 9);
    const auto leading = layout.dest.pos + engine->uiSafeArea().pos * layout.integerScale;
    const auto trailing = leading + engine->uiSafeArea().size * layout.integerScale - 1;
    CHECK(engine->windowToUi(glm::vec2(leading)) == engine->uiSafeArea().pos);
    CHECK_FALSE(engine->windowToUi(glm::vec2(leading - glm::ivec2{1, 0})));
    CHECK(engine->windowToUi(glm::vec2(trailing)) ==
          engine->uiSafeArea().pos + engine->uiSafeArea().size - 1);
    CHECK_FALSE(engine->windowToUi(glm::vec2(trailing + glm::ivec2{1, 0})));
    const auto box = button.rect();
    CHECK(box.right() <= engine->uiSafeArea().right());
    CHECK(box.bottom() <= engine->uiSafeArea().bottom());
    const auto centre = box.pos + box.size / 2;
    const auto start = layout.dest.pos + centre * layout.integerScale;
    const auto end = start + layout.integerScale - 1;
    CHECK(engine->windowToUi(glm::vec2(start)) == centre);
    CHECK(engine->windowToUi(glm::vec2(end)) == centre);
    CHECK_FALSE(engine->windowToUi(glm::vec2(layout.dest.pos)));
    CHECK_FALSE(engine->windowToUi({-1, -1}));
    const auto& frame = engine->lastFrame();
    REQUIRE(engine->lastUi().at(centre.x, centre.y).a == 255);
    CHECK(frame.at(start.x, start.y) == engine->lastUi().at(centre.x, centre.y));
    CHECK(frame.at(end.x, end.y) == frame.at(start.x, start.y));
    const auto click = [&](glm::ivec2 at) {
        engine->inputDevices().mouseMove(glm::vec2(at));
        engine->inputDevices().mouseButton(1, true);
        engine->inputDevices().mouseButton(1, false);
        REQUIRE(engine->step(1));
        CHECK(engine->cameraView() == camera);
    };
    click(layout.dest.pos);
    CHECK(presses == 0);
    click(start);
    CHECK(presses == 1);
    click(layout.dest.pos + glm::ivec2{box.pos.x - 1, centre.y} * layout.integerScale);
    CHECK(presses == 1);
    click(end);
    CHECK(presses == 2);
}

TEST_CASE("the interface selects the locale font or the game's theme independently of UI scale") {
    auto engine = makeEngine(freshFolder("interface_font"));
    auto stock = engine->defaultUiFont();
    REQUIRE(stock);
    auto latin = engine->uiFont("ui/pixel5x7_latin1.json");
    REQUIRE(latin);
    CHECK(engine->interfaceFont().font == stock.font);
    REQUIRE(engine->setLocale("de"));
    auto s = engine->settings();
    s.uiScale = 1;
    engine->setSettings(s);
    REQUIRE(engine->step(1));
    CHECK(engine->interfaceFont().font == latin.font);
    REQUIRE(engine->setLocale("en"));
    ui::Theme custom;
    custom.fontPath = "ui/pixel5x7_latin1.json";
    engine->setUiTheme(std::move(custom));
    CHECK(engine->interfaceFont().font == latin.font);
    ui::Theme missing;
    missing.fontPath = "ui/unavailable.fnt";
    engine->setUiTheme(std::move(missing));
    REQUIRE(engine->uiTheme());
    CHECK(engine->uiTheme()->font.font == stock.font);
    CHECK(engine->interfaceFont().font == stock.font);
}
