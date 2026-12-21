#include "app/engine.hpp"
#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/items/crafting.hpp"

#include <chrono>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <ostream>

TEST_CASE("crafting at the marsh persists across slot loads and does not duplicate materials") {
    using namespace obskur;
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "marsh";
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(src / "tests/fixtures/crafting", root, fs::copy_options::recursive);
    auto engine = test::makeRenderEngine(
        {.window = {240, 135}, .resolution = {240, 135}, .prefPath = (root / "prefs").string()});
    REQUIRE(engine->assets().vfs().mount(src / "assets"));
    REQUIRE(engine->assets().vfs().mount(src / "tests/projects/minimal"));
    REQUIRE(engine->assets().vfs().mount(root));
    auto manifest = parseManifest(*engine->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    SUBCASE("disabled crafting refuses to discard a saved gathering deadline") {
        std::string reason;
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &reason), reason);
        CHECK_FALSE(engine->crafting());
        auto bad = Json::parse(engine->saveData());
        auto state = Json::parse(bad["world"].get<std::string>());
        state["values"]["modules.crafting.ready.west_bank"] = 2;
        bad["world"] = state.dump();
        CHECK_FALSE(engine->restoreData(bad.dump()));
    }
    SUBCASE("active marsh") {
        manifest->systems.crafting = true;
        std::string why;
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->crafting());
        REQUIRE_FALSE(engine->projectActors());
        auto& reg = engine->scene().registry();
        auto player = [&] { return engine->players().at(0); };
        auto bag = [&]() -> rpg::Inventory& { return reg.get<rpg::Inventory>(player()); };
        reg.emplace_or_replace<rpg::Inventory>(player(), 2);
        auto use = [&](const char* knot, const char* expected) {
            DialogueRequest action;
            action.story = "weave.ink.json";
            action.knot = knot;
            action.listener = player();
            REQUIRE(engine->dialogue().start(action));
            const auto line = engine->dialogue().view().text;
            CHECK_MESSAGE(line.find(expected) != std::string::npos, line);
            engine->dialogue().end();
        };
        auto& world = engine->world();
        use("cut", "cut two reeds");
        use("work", "Check your supplies");
        CHECK(bag().count("reed") == 2);
        REQUIRE(engine->saveSlot("slot1"));
        for (int i = 0; i < 2; ++i) {
            REQUIRE(engine->loadSlot("slot1"));
            use("cut", "Leave the reeds");
            CHECK(bag().count("reed") == 2);
            CHECK(bag().count("basket") == 0);
        }
        use("pull", "gathered flax");
        use("work", "wove a basket");
        CHECK(bag().count("reed") == 0);
        CHECK(bag().count("flax") == 0);
        CHECK(bag().count("basket") == 1);
        world.setFlag("marsh.market_day", true);
        REQUIRE(engine->saveSlot("slot2"));
        auto broken = Json::parse(engine->saveData());
        auto state = Json::parse(broken["world"].get<std::string>());
        state["values"]["modules.crafting.ready.west_bank"] = -2;
        broken["world"] = state.dump();
        CHECK_FALSE(engine->restoreData(broken.dump()));
        CHECK(bag().count("basket") == 1);
        for (int i = 0; i < 2; ++i) {
            REQUIRE(engine->loadSlot("slot2"));
            CHECK(world.flag("marsh.market_day"));
            use("work", "Check your supplies");
            REQUIRE(bag().count("basket") == 1);
            world.add("clock.day");
            use("cut", "Leave the reeds");
            CHECK(bag().count("reed") == 0);
        }
        world.add("clock.day");
        use("cut", "cut two reeds");
        CHECK(bag().count("reed") == 2);
        use("pull", "Leave the flax");
        CHECK(bag().count("flax") == 0);
        CHECK(bag().remove("basket", 1) == 1);
        use("pull", "gathered flax");
        auto file = root / "data/gathering/banks.json";
        auto edit = [&](const char* defs) {
            auto stamp = fs::last_write_time(file);
            std::ofstream(file) << defs;
            fs::last_write_time(file, stamp + std::chrono::seconds(2));
            engine->pollHotReload();
        };
        edit(R"({"towpath":{"output":"flax"}})");
        CHECK_FALSE(engine->records().lastIssues().empty());
        CHECK(engine->crafting()->gather(bag(), world, "west_bank") == rpg::Gather::Depleted);
        edit(R"({"towpath":{"output":"flax"},"west_bank":{"output":"reed","days":1}})");
        CHECK(engine->records().lastIssues().empty());
        REQUIRE(engine->crafting()->craft(bag(), "weave") == rpg::Exchange::Applied);
        world.add("clock.day");
        CHECK(engine->crafting()->gather(bag(), world, "west_bank") == rpg::Gather::Depleted);
        world.add("clock.day");
        CHECK(engine->crafting()->gather(bag(), world, "west_bank") == rpg::Gather::Harvested);
        CHECK(bag().count("reed") == 1);
        world.set("modules.crafting.ready.west_bank", std::string("invalid"));
        CHECK_FALSE(engine->saveSlot("slot2"));
    }
}
