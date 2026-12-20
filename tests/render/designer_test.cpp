#include "app/game_project.hpp"
#include "core/local_file.hpp"
#include "render_fixture.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "sim/data/record_db.hpp"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <ostream>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
using Json = nlohmann::json;

TEST_CASE(
    "designer exercise repairs a stock reference then earns one pin through combat or a truce") {
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "reed-road";
    fs::remove_all(root);
    fs::create_directories(root);
    const auto dir = root / "game";
    fs::copy(src / "games/sample", dir, fs::copy_options::recursive);
    const auto addition = src / "tests/fixtures/designer/reeds";
    // The overlay keeps the original town and only appends Nera.
    auto town = Json::parse(std::ifstream(addition / "maps/town.tmj"));
    auto& objects = town["layers"].back()["objects"];
    REQUIRE(objects.back()["name"] == "nera");
    objects.erase(objects.end() - 1);
    town["nextobjectid"] = 8;
    CHECK(town == Json::parse(std::ifstream(dir / "maps/town.tmj")));
    fs::copy(addition, dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    const auto shop = dir / "data/shops/records.json";
    const auto before = readLocalText(shop);
    REQUIRE(before);
    auto launch = [&](const char* prefs) {
        auto e = test::makeRenderEngine(
            {.window = {480, 270}, .resolution = {240, 135}, .prefPath = (root / prefs).string()});
        auto& files = e->assets().vfs();
        REQUIRE(files.mount(src / "assets"));
        REQUIRE(files.mount(dir));
        auto manifest = parseManifest(*files.readText("game.json"));
        REQUIRE(manifest);
        REQUIRE(startProject(*e, *manifest));
        return e;
    };
    {
        auto e = launch("edit");
        auto& db = e->recordDb();
        REQUIRE(db.validate().empty());
        auto stock = db.value("ShopDef", "market", "stock");
        REQUIRE(stock);
        REQUIRE(stock->text.starts_with("reed_pin "));
        auto broken = stock->text;
        broken.replace(0, 8, "missing_pin");
        REQUIRE(db.setField("ShopDef", "market", "stock", scene::FieldValue::ofText(broken)));
        REQUIRE(db.validate().size() == 1);
        auto target = db.issueTarget(db.issues().front());
        REQUIRE(target);
        CHECK(target->type == "ShopDef");
        CHECK(target->id == "market");
        CHECK(db.save().empty());
        CHECK(readLocalText(shop) == before);
        REQUIRE(db.setField(target->type, target->id, "stock", *stock));
        REQUIRE(db.setField("ItemDef", "reed_pin", "description",
                            scene::FieldValue::ofText("A token from the reed road.")));
        REQUIRE(db.validate().empty());
        REQUIRE_FALSE(db.save().empty());
    }
    for (bool truce : {true, false}) {
        CAPTURE(truce);
        auto e = launch(truce ? "truce" : "fight");
        REQUIRE(e->recordDb().validate().empty());
        CHECK(e->recordDb().value("ItemDef", "reed_pin", "description")->text ==
              "A token from the reed road.");
        auto press = [&](SDL_Scancode code, int steps = 1) {
            auto& in = e->inputDevices();
            in.keyDown(static_cast<std::uint16_t>(code));
            REQUIRE(e->step(steps));
            in.keyUp(static_cast<std::uint16_t>(code));
            REQUIRE(e->step(1));
        };
        auto count = [&](const char* id) {
            return e->scene().registry().get<rpg::Inventory>(e->players().front()).count(id);
        };
        auto offer = [&](bool peaceful) {
            REQUIRE(e->runConsoleLine("/talk nera"));
            REQUIRE(e->step(2));
            for (int i = 0; i < 5 && e->dialogue().view().choices.empty(); ++i)
                press(SDL_SCANCODE_RETURN);
            REQUIRE(e->dialogue().view().choices.size() == 2);
            if (peaceful) press(SDL_SCANCODE_DOWN);
            press(SDL_SCANCODE_RETURN);
            for (int i = 0; i < 8 && e->dialogue().active(); ++i) press(SDL_SCANCODE_RETURN);
            REQUIRE_FALSE(e->dialogue().active());
        };
        auto trade = [&](bool twice = false) {
            REQUIRE(e->runConsoleLine("/talk oda"));
            REQUIRE(e->step(2));
            REQUIRE(e->uiStack().top());
            REQUIRE(e->uiStack().top()->name() == "shop");
            press(SDL_SCANCODE_DOWN);
            press(SDL_SCANCODE_RETURN);
            if (twice) press(SDL_SCANCODE_RETURN);
            press(SDL_SCANCODE_BACKSPACE);
            REQUIRE(e->uiStack().empty());
        };
        REQUIRE(e->step(2));
        press(SDL_SCANCODE_RETURN);
        press(SDL_SCANCODE_BACKSPACE);
        REQUIRE(count("gold") == 15);
        offer(true);
        CHECK(e->quests().state("reeds") == rpg::QuestState::Inactive);
        CHECK_FALSE(e->world().flag("reeds.done"));
        if (truce) {
            trade();
            CHECK(count("potion") == 1);
            CHECK(count("reed_pin") == 0);
            CHECK(count("gold") == 10);
            offer(true);
            CHECK(e->world().flag("reeds.truce"));
            CHECK(count("potion") == 0);
            CHECK(e->world().integer("crypt.slimes") == 0);
        } else {
            offer(false);
            REQUIRE(e->quests().state("reeds") == rpg::QuestState::Active);
            CHECK_FALSE(e->world().flag("reeds.done"));
            press(SDL_SCANCODE_D, 33);
            REQUIRE(e->step(60));
            REQUIRE(e->tiledMap()->path == "maps/crypt.tmj");
            press(SDL_SCANCODE_D, 42);
            press(SDL_SCANCODE_R);
            REQUIRE(e->step(30));
            CHECK(e->world().integer("crypt.slimes") >= 1);
            CHECK_FALSE(e->world().flag("reeds.truce"));
            REQUIRE(e->runConsoleLine("/warp maps/town.tmj start"));
            REQUIRE(e->step(65));
        }
        REQUIRE(e->quests().state("reeds") == rpg::QuestState::Completed);
        REQUIRE(e->world().flag("reeds.done"));
        CHECK(count("reed_pin") == 0);
        REQUIRE(e->runConsoleLine("/talk nera"));
        REQUIRE(e->step(2));
        CHECK(e->dialogue().view().text.starts_with("The road is safe."));
        for (int i = 0; i < 5 && e->dialogue().active(); ++i) press(SDL_SCANCODE_RETURN);
        REQUIRE_FALSE(e->dialogue().active());
        auto gold = count("gold");
        trade(true);
        CHECK(count("reed_pin") == 1);
        CHECK(count("gold") == gold);
        const auto saved = e->saveData();
        REQUIRE(e->restoreData(saved));
        REQUIRE(e->step(2));
        trade();
        CHECK(count("reed_pin") == 1);
        CHECK(e->world().integer("shop.market.reed_pin") == 0);
        CHECK(e->world().integer("quests.started") == 1);
    }
}
} // namespace
