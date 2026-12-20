#include "app/inventory_panel.hpp"
#include "render_fixture.hpp"
#include "rpg/items/equipment.hpp"
#include "sim/input/rebind.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
struct Market {
    fs::path root;
    Market() {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("obskur-inventory-" + std::to_string(stamp));
        REQUIRE(fs::create_directories(root / "data/items"));
        REQUIRE(fs::create_directories(root / "data/shops"));
        std::ofstream(root / "data/items/bag.json") << R"({
          "gold":{"category":"currency"},
          "tea":{"value":6,"use":"heal hp 8","description":"Warm tea"},
          "sword":{"stackSize":1,"slot":"weapon","modifiers":"attack +4"},
          "knife":{"slot":"weapon","modifiers":"attack +1"}
        })";
        std::ofstream(root / "data/shops/town.json") << R"({"stall":{"stock":"tea x4"}})";
    }
    ~Market() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

TEST_CASE("shop and inventory support buying, comparing, moving, equipping and selling with each "
          "device") {
    enum class Mode { Mouse, Keys, Pad };
    Mode mode = Mode::Mouse;
    SUBCASE("mouse") {}
    SUBCASE("keyboard") {
        mode = Mode::Keys;
    }
    SUBCASE("gamepad") {
        mode = Mode::Pad;
    }
    const bool mouse = mode == Mode::Mouse;
    Market market;
    auto e = test::makeRenderEngine({.window = {480, 270}, .resolution = {240, 135}});
    auto& vfs = e->assets().vfs();
    REQUIRE(vfs.mount(fs::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(vfs.mount(market.root));
    REQUIRE(e->records().load(vfs).empty());
    CHECK_FALSE(rpg::ItemLibrary::fromRecords(e->records()));
    REQUIRE(fs::create_directories(market.root / "data/stats"));
    std::ofstream(market.root / "data/stats/hero.json")
        << R"({"attack":{"value":3},"hp":{"resource":true,"value":10}})";
    REQUIRE(e->records().load(vfs).empty());
    auto lib = rpg::ItemLibrary::fromRecords(e->records());
    REQUIRE(lib);
    auto items = std::make_shared<const rpg::ItemLibrary>(std::move(*lib));
    auto actor = e->scene().spawn({0, 0, 0});
    auto& reg = e->scene().registry();
    auto& bag = reg.emplace<rpg::Inventory>(actor, 3);
    auto& gear = reg.emplace<rpg::Equipment>(actor);
    gear.items["weapon"] = "knife";
    REQUIRE(bag.add(*items, "gold", 12) == 0);
    REQUIRE(bag.add(*items, "sword") == 0);
    auto bindings = e->bindings();
    input::rebind(bindings, "interact", *input::parseSource("key:F"), {});
    input::rebind(bindings, "quick1", *input::parseSource("key:H"), {});
    e->setBindings(std::move(bindings));
    auto& device = e->inputDevices();
    auto step = [&] { REQUIRE(e->step(1)); };
    auto button = [&](std::uint16_t key, std::uint16_t pad) {
        if (mode == Mode::Pad)
            device.gamepadButton(pad, true);
        else
            device.keyDown(key);
        step();
        if (mode == Mode::Pad)
            device.gamepadButton(pad, false);
        else
            device.keyUp(key);
        step();
    };
    auto widget = [&](std::string_view id) {
        auto* top = e->uiStack().top();
        REQUIRE(top);
        auto* w = top->root().find(id);
        REQUIRE(w);
        return w;
    };
    auto point = [&](std::string_view id) {
        const auto box = widget(id)->rect();
        const auto& layout = e->uiLayout();
        device.mouseMove(
            glm::vec2(layout.dest.pos + (box.pos + box.size / 2) * layout.integerScale));
        step();
    };
    auto right = [&] { button(SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT); };
    auto down = [&] { button(SDL_SCANCODE_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN); };
    auto confirm = [&](std::string_view id) {
        if (mouse) {
            point(id);
            device.mouseButton(1, true);
            device.mouseButton(1, false);
            step();
        } else {
            REQUIRE(e->uiStack().top()->focus() == widget(id));
            button(SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_SOUTH);
        }
    };
    auto back = [&](std::string_view id) {
        if (mouse)
            confirm(id);
        else
            button(SDL_SCANCODE_ESCAPE, SDL_GAMEPAD_BUTTON_EAST);
    };
    auto pick = [&](std::string_view id) {
        if (mouse) {
            point(id);
            device.mouseButton(1, true);
            step();
        } else {
            REQUIRE(e->uiStack().top()->focus() == widget(id));
            button(SDL_SCANCODE_F, SDL_GAMEPAD_BUTTON_WEST);
        }
    };
    auto drop = [&](std::string_view id) {
        if (mouse) {
            point(id);
            device.mouseButton(1, false);
            step();
        } else
            confirm(id);
    };
    auto tip = [&](std::string_view id) {
        auto* label = dynamic_cast<ui::Label*>(widget(id));
        REQUIRE(label);
        return label->text();
    };
    REQUIRE(e->openShop("stall", actor));
    step();
    confirm("buy");
    if (!mouse) down();
    confirm("trade");
    confirm("trade");
    REQUIRE(bag.count("tea") == 2);
    CHECK(bag.count("gold") == 0);
    const auto before = bag.toJson();
    confirm("trade");
    CHECK(bag.toJson() == before);
    CHECK(gear.item("weapon") == "knife");
    back("back");
    REQUIRE(e->uiStack().empty());

    CharacterScreenDesc desc;
    desc.actor = actor;
    desc.items = items;
    auto& screen = pushCharacterScreen(*e, desc);
    step();
    REQUIRE(screen.root().rect().size.y <= 135);
    REQUIRE(screen.root().rect().size.x <= 240);
    if (mouse) point("character.slot0");
    CHECK(tip("character.tooltip").find("attack +1 > attack +4") != std::string::npos);
    if (mode == Mode::Keys) CHECK(tip("character.hint").starts_with("F "));
    pick("character.slot0");
    if (mouse) {
        device.mouseMove({-1, -1});
        device.mouseButton(1, false);
        step();
    } else
        back("");
    REQUIRE(e->uiStack().top() == &screen);
    CHECK(bag.toJson() == before);
    pick("character.slot0");
    if (!mouse) down();
    drop("character.quick0");
    CHECK(bag.toJson() == before);
    CHECK(gear.item("weapon") == "knife");
    CHECK(gear.items.size() == 1);
    if (!mouse) button(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
    pick("character.slot0");
    if (!mouse) right();
    drop("character.slot1");
    REQUIRE(bag.slots()[0].item == "tea");
    REQUIRE(bag.slots()[1].item == "sword");
    pick("character.slot1");
    if (!mouse) {
        down();
        right();
    }
    drop("character.wear");
    REQUIRE(gear.item("weapon") == "sword");
    CHECK(bag.count("knife") == 1);
    if (!mouse) {
        button(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        button(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        button(SDL_SCANCODE_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    } else
        point("character.slot0");
    CHECK(tip("character.tooltip").find("Warm tea") != std::string::npos);
    pick("character.slot0");
    if (!mouse) down();
    drop("character.quick0");
    REQUIRE(bag.quickSlots()[0] == "tea");
    auto* quick = dynamic_cast<ui::Button*>(widget("character.quick0"));
    REQUIRE(quick);
    CHECK(quick->text.starts_with(mode == Mode::Pad ? "L3" : "H "));
    if (!mouse) {
        button(SDL_SCANCODE_F, SDL_GAMEPAD_BUTTON_WEST);
        CHECK(bag.quickSlots()[0].empty());
        button(SDL_SCANCODE_UP, SDL_GAMEPAD_BUTTON_DPAD_UP);
        pick("character.slot0");
        down();
        drop("character.quick0");
    }
    if (mode == Mode::Pad) point("character.slot0"); // East must not click the tea.
    back("character.back");
    REQUIRE(e->uiStack().empty());
    CHECK(bag.count("tea") == 2);
    if (mouse) {
        bag.setCapacity(12);
        REQUIRE(bag.add(*items, "sword", 9) == 0);
        pushCharacterScreen(*e, desc);
        step();
        pick("character.slot0");
        bag.remove("tea", 1);
        auto changed = bag.toJson();
        drop("character.slot1");
        CHECK(bag.toJson() == changed);
        REQUIRE(bag.add(*items, "tea") == 0);
        pick("character.slot0");
        point("character.next");
        REQUIRE(e->step(24));
        auto* list = dynamic_cast<ui::ScrollView*>(widget("character.slots"));
        REQUIRE(list);
        REQUIRE(list->scroll > 0);
        drop("character.slot10");
        CHECK(bag.slots()[10].item == "tea");
        confirm("character.prev");
        CHECK(list->scroll == 0);
        back("character.back");
    }
    REQUIRE(e->openShop("stall", actor));
    step();
    if (!mouse) right();
    confirm("sell");
    if (!mouse) down();
    confirm("trade");
    CHECK(bag.count("gold") == 3);
    CHECK(bag.count("tea") == 1);
    CHECK(bag.quickSlots()[0] == "tea");
    CHECK_FALSE(useQuickItem(*e, actor, *items, 2));
    CHECK_FALSE(useQuickItem(*e, actor, *items, 1));
    reg.remove<rpg::Inventory>(actor);
    step();
    CHECK(e->uiStack().empty());
    CHECK_FALSE(useQuickItem(*e, actor, *items, 0));
    pushCharacterScreen(*e, desc);
    reg.destroy(actor);
    step();
    CHECK(e->uiStack().empty());
    CHECK_FALSE(useQuickItem(*e, actor, *items, 0));
}
} // namespace
