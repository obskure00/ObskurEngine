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
    s.masterVolume = 0.5f;
    s.musicVolume = 0.25f;
    s.scaleMode = ScaleMode::Fit;
    s.fullscreen = true;
    s.vsync = false;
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
