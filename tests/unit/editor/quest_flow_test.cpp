#include "core/local_file.hpp"
#include "editor/quest_flow.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/record_links.hpp"
#include "rpg/records.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/assets/vfs.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::editor;
using scene::FieldValue;
namespace fs = std::filesystem;
using Json = nlohmann::json;

TEST_CASE("dialogue preview starts the sample quest in its private world and resets its history") {
    assets::Vfs vfs;
    const auto root = fs::path(OBSKUR_SOURCE_DIR) / "games/sample";
    REQUIRE(vfs.mount(root));
    data::Records records;
    rpg::registerRecords(records);
    REQUIRE(records.load(vfs).empty());
    data::RecordDb db(records, vfs, root, rpg::recordGrammar());
    CHECK(checkKnots(records, vfs).empty());
    auto flow = inspectQuest(records, "crypt");
    REQUIRE(flow.stages.size() == 2);
    CHECK(flow.issues.empty());
    CHECK(flow.stages[0].objectives.size() == 3);
    CHECK(flow.stages[1].incoming == std::vector<std::string>{"search"});
    CHECK(flow.stages[1].next == "complete");
    CHECK(flow.stages[1].reachable);
    CHECK(flow.rewards == "flag crypt.done, bell 1");
    rpg::WorldState live;
    live.set("quests.started", std::int64_t{47});
    rpg::QuestTracker tracker(records, live);
    const auto before = live.values();
    StorySample sample;
    sample.npc = "mira";
    StoryPreview preview;
    REQUIRE_MESSAGE(preview.start(db, vfs, sample), preview.view().error);
    const auto& view = preview.view();
    REQUIRE(view.choices.size() == 2);
    CHECK_FALSE(preview.choose(9));
    CHECK(view.history.empty());
    REQUIRE(preview.choose(1));
    CHECK(view.history.size() == 1);
    REQUIRE(preview.choose(0));
    CHECK(view.history.size() == 2);
    CHECK(view.choices.empty());
    CHECK(Json::parse(view.values).at("quest.crypt.state") == "active");
    CHECK(Json::parse(view.values).at("quests.started") == 1);
    CHECK(tracker.state("crypt") == rpg::QuestState::Inactive);
    CHECK(live.values() == before);
    sample.world = R"({"quest.crypt.stage":2})";
    REQUIRE(preview.start(db, vfs, sample));
    CHECK(view.history.empty());
    CHECK(view.choices.empty());
    REQUIRE_FALSE(view.transcript.empty());
    CHECK(view.transcript.front().find("You found it!") != std::string::npos);
    CHECK_FALSE(db.dirty());
    CHECK(live.values() == before);
}
} // namespace

namespace {
struct StoryFiles {
    fs::path root;
    assets::Vfs vfs;
    data::Records records;
    void put(const std::string& path, const std::string& content) const {
        fs::create_directories((root / path).parent_path());
        std::ofstream(root / path, std::ios::binary) << content;
    }
    explicit StoryFiles(const char* name)
        : root(fs::temp_directory_path() / "obskur_tests" / name) {
        fs::remove_all(root);
        put("data/items/items.json", R"({"key":{},"potion":{}})");
        put("data/npcs/folk.json",
            R"({"mira":{"story":"mira.ink.json","knot":"town","name":"@name"}})");
        put("data/quests/bell.json",
            R"({"bell":{"stages":"ask,hidden,return","rewards":"flag done"}})");
        put("data/quest_stages/bell.json", R"({
          "bell.ask":{"objectives":"talk mira; flag bypass","any":true,"next":"return"},
          "bell.hidden":{"next":"fail"},
          "bell.return":{"rewards":"flag done"}
        })");
        put("strings/de.json", R"({"hello":"Hallo","name":"Hirtin"})");
        put("strings/en.json", R"({"hello":"Hello","name":"Shepherd"})");
        put("mira.ink", "Inky source");
        put("saves/slot.json", "keep");
        auto json = readLocalText(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/ink/mira.ink.json");
        REQUIRE(json);
        const std::string greeting = "^Good morning, traveller. ";
        auto where = json->find(greeting);
        REQUIRE(where != std::string::npos);
        json->replace(where, greeting.size(), "^@hello");
        put("mira.ink.json", *json);
        REQUIRE(vfs.mount(root));
        rpg::registerRecords(records);
        REQUIRE(records.load(vfs).empty());
    }
    data::RecordDb db() { return data::RecordDb(records, vfs, root, rpg::recordGrammar()); }
};

TEST_CASE("quest flow traces jumps, failure, disconnected stages, cycles and repeated rewards") {
    StoryFiles files("quest_graph");
    auto db = files.db();
    auto flow = inspectQuest(files.records, "bell");
    auto has = [&](std::string_view message) {
        return std::ranges::any_of(
            flow.issues, [&](auto& i) { return i.message.find(message) != std::string::npos; });
    };
    REQUIRE(flow.stages.size() == 3);
    CHECK(flow.stages[0].any);
    CHECK(flow.stages[0].requirements == "talk mira; flag bypass");
    CHECK(flow.stages[0].objectives.size() == 2);
    CHECK_FALSE(flow.stages[1].reachable);
    CHECK(flow.stages[1].next == "fail");
    CHECK(flow.stages[2].incoming == std::vector<std::string>{"ask"});
    CHECK(has("Unreachable"));
    CHECK(has("Duplicate reward"));
    CHECK_FALSE(flow.cycle);
    auto change = [&](const char* id, const char* key, const char* value) {
        REQUIRE(db.setField("QuestStageDef", id, key, FieldValue::ofText(value)));
        auto snapshot = db.snapshot();
        REQUIRE(snapshot);
        flow = inspectQuest(*snapshot, "bell");
    };
    change("bell.return", "rewards", "flag other");
    CHECK_FALSE(has("Duplicate reward"));
    change("bell.ask", "next", "hidden");
    CHECK(flow.stages[1].reachable);
    CHECK_FALSE(flow.stages[2].reachable);
    change("bell.hidden", "next", "ask");
    CHECK(flow.cycle);
    StoryPreview preview;
    StorySample sample;
    sample.npc = "mira";
    CHECK_FALSE(preview.start(db, files.vfs, sample));
    CHECK(preview.view().error.find("cyclic") != std::string::npos);
    change("bell.hidden", "next", "missing");
    CHECK(has("Unknown next"));
    change("bell.hidden", "next", "");
    CHECK(flow.issues.empty());
    change("bell.ask", "objectives", "invalid verb");
    CHECK_FALSE(flow.issues.empty());
    change("bell.ask", "rewards", "xp 5, xp 5");
    CHECK(has("Duplicate reward"));
    REQUIRE(db.remove("QuestStageDef", "bell.hidden"));
    auto snapshot = db.snapshot();
    REQUIRE(snapshot);
    flow = inspectQuest(*snapshot, "bell");
    CHECK(has("Missing stage"));
    CHECK_FALSE(inspectQuest(files.records, "missing").issues.empty());
}

TEST_CASE(
    "Ink preview reaches both endings, translates by locale and leaves source and saves intact") {
    StoryFiles files("story_endings");
    auto db = files.db();
    StorySample sample;
    sample.npc = "mira";
    sample.locale = "de";
    sample.world =
        R"({"gold":3,"quest.stage":1,"item.key":1,"flag":true,"mood":"quiet","scale":1.5})";
    auto compiled = readLocalText(files.root / "mira.ink.json");
    StoryPreview preview;
    const auto& view = preview.view();
    REQUIRE_MESSAGE(preview.start(db, files.vfs, sample), view.error);
    REQUIRE_FALSE(view.transcript.empty());
    CHECK(view.transcript.front() == "Hirtin  Hallo");
    CHECK(view.choices == std::vector<std::string>{"Ask about the crypt", "Leave"});
    REQUIRE(preview.choose(0));
    CHECK(view.choices.empty());
    CHECK(view.history == std::vector<std::string>{"Ask about the crypt"});
    CHECK(Json::parse(view.values).at("quest.stage") == 2);
    CHECK(Json::parse(view.values).at("mood") == "worried");
    sample.locale = "en";
    sample.world = "{}";
    REQUIRE(preview.start(db, files.vfs, sample));
    REQUIRE(view.choices.size() == 3);
    CHECK(view.transcript.front() == "Shepherd  Hello");
    REQUIRE(preview.choose(1));
    CHECK(Json::parse(view.values).at("item.potion") == 1);
    CHECK(Json::parse(view.values).at("gold") == 5);
    REQUIRE(preview.choose(1));
    CHECK(view.history.back() == "Leave");
    CHECK(view.choices.empty());
    CHECK(std::ranges::any_of(view.transcript, [](const auto& line) {
        return line.find("Farewell.") != std::string::npos;
    }));
    sample.knot = "shop";
    REQUIRE(preview.start(db, files.vfs, sample));
    CHECK(view.history.empty());
    CHECK(view.transcript.front().find("closed") != std::string::npos);
    preview.clear();
    CHECK(view.values.empty());
    CHECK_FALSE(preview.choose(0));
    CHECK(readLocalText(files.root / "saves/slot.json") == "keep");
    CHECK(readLocalText(files.root / "mira.ink") == "Inky source");
    CHECK(readLocalText(files.root / "mira.ink.json") == compiled);
    CHECK_FALSE(db.dirty());
}

TEST_CASE("story checks reject missing knots, malformed inputs and unsupported calls without stale "
          "choices") {
    StoryFiles files("story_issues");
    auto db = files.db();
    StorySample sample;
    sample.npc = "mira";
    StoryPreview preview;
    auto reject = [&] {
        CHECK_FALSE(preview.start(db, files.vfs, sample));
        CHECK_FALSE(preview.view().error.empty());
        CHECK(preview.view().choices.empty());
        CHECK_FALSE(preview.choose(0));
    };
    REQUIRE(preview.start(db, files.vfs, sample));
    REQUIRE(db.setField("NpcDef", "mira", "knot", FieldValue::ofText("absent")));
    auto draft = db.snapshot();
    REQUIRE(draft);
    auto issues = checkKnots(*draft, files.vfs);
    REQUIRE(issues.size() == 1);
    CHECK(issues.front().type == "NpcDef");
    CHECK(issues.front().id == "mira");
    CHECK(issues.front().message.find("Unknown knot") != std::string::npos);
    reject();
    db.open();
    REQUIRE(db.setField("NpcDef", "mira", "story", FieldValue::ofText("mira.ink")));
    auto uncompiled = db.snapshot();
    REQUIRE(uncompiled);
    CHECK(checkKnots(*uncompiled, files.vfs).size() == 1);
    reject();
    db.open();
    sample.locale = "unknown";
    reject();
    sample.locale.clear();
    for (auto invalid : {"[]", "{", R"({"gold":"no"})", R"({"array":[]})", R"({"item.key":-5})",
                         R"({"n":18446744073709551615})", R"({"n":-2147483649})", R"({"n":1e70})",
                         R"({"item.no":1})"}) {
        CAPTURE(invalid);
        sample.world = invalid;
        reject();
    }
    sample.world = "{}";
    sample.npc = "missing";
    reject();
    sample.npc = "mira";
    auto source = readLocalText(files.root / "mira.ink.json");
    REQUIRE(source);
    auto pos = source->find("has_item");
    REQUIRE(pos != std::string::npos);
    source->replace(pos, 8, "external");
    files.put("mira.ink.json", *source);
    reject();
    for (auto broken : {"not json", R"({"inkVersion":21,"root":[]})", R"({"inkVersion":21})"}) {
        files.put("mira.ink.json", broken);
        CHECK(checkKnots(files.records, files.vfs).size() == 1);
        reject();
    }
    REQUIRE(fs::remove(files.root / "mira.ink.json"));
    reject();
}
} // namespace

TEST_CASE("previewed Ink actions use private rewards and record side effects instead of "
          "dispatching them") {
    StoryFiles files("story_effects");
    auto db = files.db();
    // Compact compiled test story equivalent to stock Ink external calls.
    files.put("mira.ink.json", R"ink({"inkVersion":21,"root":[[{"->":"town"},null],"done",{"town":[
        "ev","str","^bell","/str",{"x()":"start_quest","exArgs":1},"pop","/ev","\n",
        "ev","str","^bell","/str",{"x()":"advance_quest","exArgs":1},"pop","/ev","\n",
        "ev","str","^bell","/str",{"x()":"advance_quest","exArgs":1},"pop","/ev","\n",
        "ev","str","^gate","/str",true,{"x()":"set_flag","exArgs":2},"pop","/ev","\n",
        "ev","str","^key","/str",1,{"x()":"take_item","exArgs":2},"pop","/ev","\n",
        "ev","str","^bell","/str",{"x()":"play_sfx","exArgs":1},"pop","/ev","\n",
        "ev","str","^merch","/str",{"x()":"open_shop","exArgs":1},"pop","/ev","\n",
        "^Done","#","^cutscene:exit","/#","\n","end",null]}],"listDefs":{}})ink");
    REQUIRE(
        db.setField("QuestStageDef", "bell.return", "rewards", FieldValue::ofText("xp 3, potion")));
    StoryPreview preview;
    StorySample sample;
    sample.npc = "mira";
    sample.world = R"({"item.key":1})";
    auto& view = preview.view();
    REQUIRE_MESSAGE(preview.start(db, files.vfs, sample), view.error);
    auto values = Json::parse(view.values);
    CHECK(values["quest.bell.state"] == "completed");
    CHECK(values["gate"] == true);
    CHECK(values["done"] == true);
    CHECK(values["item.potion"] == 1);
    CHECK_FALSE(values.contains("item.key"));
    CHECK(view.effects == std::vector<std::string>{"Grant XP 3", "play_sfx bell", "open_shop merch",
                                                   "cutscene:exit"});
    REQUIRE(db.setField("QuestStageDef", "bell.ask", "next", FieldValue::ofText("hidden")));
    REQUIRE(preview.start(db, files.vfs, sample));
    values = Json::parse(view.values);
    CHECK(values["quest.bell.state"] == "failed");
    CHECK_FALSE(values.contains("done"));
    CHECK_FALSE(values.contains("item.potion"));
    CHECK(readLocalText(files.root / "saves/slot.json") == "keep");
}

TEST_CASE("preview caps repeated choices and long transcripts and can restart afterwards") {
    StoryFiles files("story_bounds");
    auto db = files.db();
    StoryPreview preview;
    StorySample sample;
    sample.npc = "mira";
    const auto& view = preview.view();
    // A repeatable choice returns to the same knot.
    files.put("mira.ink.json", R"ink({"inkVersion":21,"root":[[{"->":"town"},null],"done",{"town":[
        ["ev","str","^Again","/str","/ev",{"*":".^.c-0","flg":4},
        {"c-0":["\n","^Back","\n",{"->":"town"},{"#f":5}]}],null]}],"listDefs":{}})ink");
    REQUIRE_MESSAGE(preview.start(db, files.vfs, sample), view.error);
    for (int count = 0; count < 64; ++count) REQUIRE(preview.choose(0));
    CHECK_FALSE(preview.choose(0));
    CHECK(view.history.size() == 64);
    CHECK(view.choices.empty());
    CHECK(view.error.find("choice limit") != std::string::npos);

    auto story = Json::parse(
        R"({"inkVersion":21,"root":[[{"->":"town"},null],"done",{"town":[]}],"listDefs":{}})");
    auto& lines = story["root"].back()["town"];
    for (int n = 0; n < 513; ++n) {
        lines.push_back("^Line");
        lines.push_back("\n");
    }
    lines.push_back("end");
    lines.push_back(nullptr);
    files.put("mira.ink.json", story.dump());
    CHECK_FALSE(preview.start(db, files.vfs, sample));
    CHECK(view.transcript.size() == 512);
    CHECK(view.history.empty());
    CHECK(view.error.find("line limit") != std::string::npos);
    lines = Json::array({"^Short", "\n", "end", nullptr});
    files.put("mira.ink.json", story.dump());
    REQUIRE(preview.start(db, files.vfs, sample));
    CHECK(view.transcript.size() == 1);
    CHECK(view.error.empty());
}
