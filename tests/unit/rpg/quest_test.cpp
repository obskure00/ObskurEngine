// Quests (roadmap M14.3): records with stages, objectives and rewards, tracked from the scene's
// events and kept in the world state, where Ink reads the stage.

#include "rpg/actors/controller.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/dialogue/ink.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace rpg = obskur::rpg;

namespace {

const char* const kQuests = R"({
  "crypt": {
    "name": "The crypt",
    "description": "Mira worries about the crypt.",
    "stages": "find_key, report",
    "rewards": "potion 2, gold 50, xp 120, flag crypt.done"
  },
  "lost": {"name": "Lost", "stages": "wait"},
  "doomed": {"name": "Doomed", "stages": "try, after"}
})";

const char* const kStages = R"({
  "crypt.find_key": {
    "description": "Find the crypt key and clear out the slimes.",
    "objectives": "collect key; defeat slime 2; interact lever \"Pull the old lever\""
  },
  "crypt.report": {
    "description": "Tell Mira what you found.",
    "objectives": "talk mira",
    "rewards": "flag crypt.reported"
  },
  "lost.wait": {"description": "Nothing to do."},
  "doomed.try": {"objectives": "custom spoiled; flag doomed.ok", "any": true, "next": "fail"},
  "doomed.after": {}
})";

struct Fixture {
    obskur::data::Records records;
    rpg::WorldState world;
    obskur::scene::Scene scene;
    std::shared_ptr<const rpg::ItemLibrary> items;
    entt::entity hero = entt::null;
    std::int64_t xp = 0;
    std::vector<std::string> events;

    Fixture() {
        rpg::registerQuestRecords(records);
        const std::map<std::string, std::string> files{{"data/quests/q.json", kQuests},
                                                       {"data/quest_stages/s.json", kStages}};
        obskur::data::RecordSource source;
        source.list = [&files](std::string_view folder) {
            std::vector<std::string> out;
            for (const auto& [path, text] : files) {
                if (path.starts_with(std::string(folder) + "/")) out.push_back(path);
            }
            return out;
        };
        source.read = [&files](std::string_view file) -> std::optional<std::string> {
            const auto it = files.find(std::string(file));
            if (it == files.end()) return std::nullopt;
            return it->second;
        };
        const auto issues = records.load(source);
        CHECK(issues.empty());

        std::vector<rpg::ItemDef> defs(3);
        defs[0].id = "key";
        defs[1].id = "potion";
        defs[2].id = "gold";
        defs[2].category = "currency";
        auto lib = rpg::ItemLibrary::build(defs, {}, nullptr, nullptr, nullptr);
        REQUIRE(lib.has_value());
        items = std::make_shared<const rpg::ItemLibrary>(std::move(*lib));

        hero = scene.spawn({0.0f, 0.0f, 0.0f});
        scene.registry().emplace<rpg::PlayerController>(hero);
        scene.registry().emplace<rpg::Inventory>(hero, rpg::Inventory(8));

        auto& ev = scene.events();
        ev.sink<rpg::QuestStarted>().connect<&Fixture::started>(*this);
        ev.sink<rpg::QuestStageChanged>().connect<&Fixture::staged>(*this);
        ev.sink<rpg::QuestCompleted>().connect<&Fixture::completed>(*this);
        ev.sink<rpg::QuestFailed>().connect<&Fixture::failed>(*this);
    }

    void started(const rpg::QuestStarted& e) { events.push_back("start " + e.quest); }
    void staged(const rpg::QuestStageChanged& e) {
        events.push_back("stage " + e.quest + " " + e.stage + " " + std::to_string(e.index));
    }
    void completed(const rpg::QuestCompleted& e) { events.push_back("done " + e.quest); }
    void failed(const rpg::QuestFailed& e) { events.push_back("failed " + e.quest); }

    template <class E>
    void fire(E e) {
        scene.events().enqueue(std::move(e));
        scene.events().update();
    }
};

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

} // namespace

TEST_CASE("quest objectives and rewards parse, with errors for bad ones") {
    std::vector<std::string> errors;
    const auto list = rpg::parseObjectives(
        "collect key; defeat any 3; talk mira; flag door.open \"Open the door\"; bogus x; "
        "talk mira 2",
        &errors);
    REQUIRE(list.size() == 4);
    CHECK(list[0].kind == rpg::ObjectiveKind::Collect);
    CHECK(list[0].count == 1);
    CHECK(list[0].text == "Collect key");
    CHECK(list[1].text == "Defeat 3 enemies");
    CHECK(list[2].text == "Talk to mira");
    CHECK(list[3].kind == rpg::ObjectiveKind::Flag);
    CHECK(list[3].text == "Open the door");
    CHECK(errors.size() == 2);

    errors.clear();
    const auto rewards = rpg::parseRewards("potion 2, xp 50, flag a.b, gold, xp, a b c", &errors);
    REQUIRE(rewards.size() == 4);
    CHECK(rewards[0].target == "potion");
    CHECK(rewards[0].amount == 2);
    CHECK(rewards[1].kind == rpg::Reward::Kind::Experience);
    CHECK(rewards[2].kind == rpg::Reward::Kind::Flag);
    CHECK(rewards[3].amount == 1);
    CHECK(errors.size() == 2);
}

TEST_CASE("a quest completes by collecting, defeating, interacting and talking") {
    Fixture f;
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);
    tracker.setRewards(
        {.items = f.items, .grantExperience = [&f](entt::entity, std::int64_t n) { f.xp += n; }});

    CHECK(tracker.state("crypt") == rpg::QuestState::Inactive);
    CHECK(tracker.stageIndex("crypt") == 0);
    REQUIRE(tracker.start("crypt"));
    CHECK_FALSE(tracker.start("crypt"));
    CHECK_FALSE(tracker.start("nothing"));
    CHECK(tracker.tracked() == "crypt"); // the first quest started is tracked
    CHECK(tracker.state("crypt") == rpg::QuestState::Active);
    CHECK(f.world.integer("quest.crypt.stage") == 1);
    CHECK(f.world.text("quest.crypt.at") == "find_key");

    auto& inventory = f.scene.registry().get<rpg::Inventory>(f.hero);
    inventory.add(*f.items, "key");
    f.fire(rpg::PickedUp{.collector = f.hero, .item = "key", .count = 1});
    CHECK(tracker.progress("crypt", 0) == 1);
    f.fire(rpg::EnemyDefeated{.enemy = "bat"});
    f.fire(rpg::EnemyDefeated{.enemy = "slime"});
    CHECK(tracker.progress("crypt", 1) == 1);
    const auto mid = tracker.view("crypt");
    REQUIRE(mid.has_value());
    CHECK(mid->description == "Find the crypt key and clear out the slimes.");
    REQUIRE(mid->objectives.size() == 3);
    CHECK(mid->objectives[0].done);
    CHECK(mid->objectives[1].count == 1);
    CHECK(mid->objectives[1].needed == 2);
    CHECK(mid->objectives[2].text == "Pull the old lever");
    f.fire(rpg::EnemyDefeated{.enemy = "slime"});
    f.fire(rpg::EnemyDefeated{.enemy = "slime"}); // capped at 2
    CHECK(tracker.progress("crypt", 1) == 2);
    CHECK(tracker.stageIndex("crypt") == 1);

    // The lever: by its Name.
    const auto lever = f.scene.spawn({4.0f, 0.0f, 0.0f});
    f.scene.registry().emplace<obskur::scene::Name>(lever, obskur::scene::Name{"lever"});
    f.fire(rpg::Interacted{.actor = f.hero, .target = lever, .kind = "use"});
    CHECK(tracker.stageIndex("crypt") == 2);
    CHECK(tracker.stage("crypt") == "report");
    CHECK(tracker.progress("crypt", 0) == 0); // counts start over

    f.fire(rpg::Talked{.actor = f.hero, .npc = entt::null, .def = "guard"});
    CHECK(tracker.state("crypt") == rpg::QuestState::Active);
    f.fire(rpg::Talked{.actor = f.hero, .npc = entt::null, .def = "mira"});
    f.scene.events().update(); // the quest events sent while handling the last one
    CHECK(tracker.state("crypt") == rpg::QuestState::Completed);
    CHECK(f.world.integer("quest.crypt.stage") == 3);
    CHECK(f.world.flag("crypt.reported"));
    CHECK(f.world.flag("crypt.done"));
    CHECK(inventory.count("potion") == 2);
    CHECK(inventory.purse().at("gold") == 50);
    CHECK(f.xp == 120);
    CHECK(tracker.tracked().empty());
    CHECK(f.events == std::vector<std::string>{"start crypt", "stage crypt find_key 1",
                                               "stage crypt report 2", "done crypt"});
    CHECK(tracker.issues() == std::vector<std::string>{"no quest nothing"});
}

TEST_CASE("quest stages: advance, jumps, any-of objectives, failing and the journal order") {
    Fixture f;
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);

    REQUIRE(tracker.start("lost"));
    REQUIRE(tracker.start("doomed"));
    CHECK(tracker.tracked() == "lost");
    tracker.track("doomed");
    // A stage without objectives waits for advance().
    f.scene.events().update();
    CHECK(tracker.state("lost") == rpg::QuestState::Active);
    REQUIRE(tracker.advance("lost"));
    CHECK(tracker.state("lost") == rpg::QuestState::Completed);
    CHECK_FALSE(tracker.advance("lost"));

    // Any one objective ends the stage; its next is "fail".
    CHECK_FALSE(tracker.completeObjective("doomed", "unknown"));
    f.world.setFlag("doomed.ok", true);
    CHECK(tracker.state("doomed") == rpg::QuestState::Failed);
    CHECK(tracker.tracked().empty());

    const auto journal = tracker.journal();
    REQUIRE(journal.size() == 2);
    CHECK(journal[0].id == "lost"); // completed before failed
    CHECK(journal[1].id == "doomed");
    CHECK(journal[1].state == rpg::QuestState::Failed);

    // setStage starts a quest at a stage.
    REQUIRE(tracker.setStage("crypt", "report"));
    CHECK(tracker.stageIndex("crypt") == 2);
    CHECK(tracker.journal().front().id == "crypt"); // active ones first

    // Progress lives in the world state: a fresh tracker over it sees the same.
    rpg::QuestTracker again(f.records, f.world);
    CHECK(again.state("crypt") == rpg::QuestState::Active);
    CHECK(again.stage("crypt") == "report");
}

TEST_CASE("Ink reads the quest stage from the world state and starts the quest") {
    Fixture f;
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);
    std::string error;
    const auto story = rpg::InkStory::fromJson(
        readFile(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/quests/crypt.ink.json"),
        &error);
    REQUIRE_MESSAGE(story, error);
    const auto line = [&] {
        rpg::InkRunner runner(story);
        runner.bindWorldState(f.world);
        runner.bind("start_quest",
                    [&](std::span<const rpg::InkValue> a) -> std::optional<rpg::InkValue> {
                        return rpg::InkValue{tracker.start(std::get<std::string>(a[0]))};
                    });
        const std::string text = runner.next().text;
        while (runner.canContinue()) runner.next(); // runs start_quest after the line
        runner.unbindWorldState();
        return text;
    };
    CHECK(line() == "Have you seen the crypt?");
    CHECK(tracker.state("crypt") == rpg::QuestState::Active);
    CHECK(line() == "Find the key and clear out the slimes.");
    tracker.advance("crypt");
    CHECK(line() == "You found it! Tell me everything.");
    tracker.advance("crypt");
    CHECK(line() == "Thank you, hero.");
}

TEST_CASE("collect objectives still count an item when the party total exceeds int") {
    Fixture f;
    auto& registry = f.scene.registry();
    const auto second = f.scene.spawn({1.0f, 0.0f, 0.0f});
    registry.emplace<rpg::PlayerController>(second);
    auto& extra = registry.emplace<rpg::Inventory>(second);
    REQUIRE(extra.add(*f.items, "key", 1) == 0);
    REQUIRE(registry.get<rpg::Inventory>(f.hero).fromJson(R"({"slots":[["key",2147483647]]})"));
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);
    REQUIRE(tracker.start("crypt"));
    CHECK(tracker.progress("crypt", 0) == 1);
}

TEST_CASE("quest pickups report only credited items and currency") {
    Fixture f;
    struct Log {
        std::vector<rpg::PickedUp> rewards;
        void got(const rpg::PickedUp& event) { rewards.push_back(event); }
    } log;
    f.scene.events().sink<rpg::PickedUp>().connect<&Log::got>(log);
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);
    tracker.setRewards({.items = f.items, .grantExperience = {}});
    auto& bag = f.scene.registry().get<rpg::Inventory>(f.hero);
    int expectedPotions = 2;
    int expectedCoins = 50;
    SUBCASE("full credit") {}
    SUBCASE("one free space in a stack and two coins below the balance limit") {
        REQUIRE(bag.fromJson(
            R"({"capacity":1,"slots":[["potion",98]],"purse":{"gold":9223372036854775805}})"));
        expectedPotions = 1;
        expectedCoins = 2;
    }
    SUBCASE("no space") {
        REQUIRE(bag.fromJson(R"({"capacity":0,"slots":[],"purse":{"gold":9223372036854775807}})"));
        expectedPotions = expectedCoins = 0;
    }
    const auto potions = bag.count("potion");
    const auto coins = bag.purse().empty() ? std::int64_t{0} : bag.purse().at("gold");
    REQUIRE(tracker.setStage("crypt", "report"));
    REQUIRE(tracker.advance("crypt"));
    f.scene.events().update();
    CHECK(tracker.state("crypt") == rpg::QuestState::Completed);
    CHECK(bag.count("potion") == potions + expectedPotions);
    CHECK(bag.purse().at("gold") == coins + expectedCoins);
    CHECK(log.rewards.size() == (expectedPotions ? 2u : 0u));
    if (expectedPotions) {
        REQUIRE(log.rewards.size() == 2);
        CHECK(log.rewards[0].collector == f.hero);
        CHECK(log.rewards[0].item == "potion");
        CHECK(log.rewards[0].count == expectedPotions);
        CHECK(log.rewards[1].collector == f.hero);
        CHECK(log.rewards[1].item == "gold");
        CHECK(log.rewards[1].count == expectedCoins);
    }
    CHECK(tracker.issues().size() == (expectedPotions == 2 ? 0u : 2u));
    f.scene.events().sink<rpg::PickedUp>().disconnect<&Log::got>(log);
}

TEST_CASE("world deadlines persist across midnight and expire once without rewards") {
    Fixture f;
    rpg::QuestTracker tracker(f.records, f.world);
    tracker.attach(f.scene);
    REQUIRE(tracker.start("crypt"));
    CHECK_FALSE(tracker.setDeadline("crypt", 1));
    f.world.setHour(23.75);
    CHECK_FALSE(tracker.setDeadline("lost", 1));
    CHECK_FALSE(tracker.setDeadline("crypt", 0));
    CHECK_FALSE(tracker.setDeadline("crypt", -1));
    CHECK_FALSE(tracker.setDeadline("crypt", std::numeric_limits<double>::infinity()));
    CHECK_FALSE(tracker.setDeadline("crypt", std::numeric_limits<double>::quiet_NaN()));
    REQUIRE(tracker.setDeadline("crypt", 0.25));
    REQUIRE(tracker.setDeadline("crypt", 0.5));
    REQUIRE(tracker.start("lost"));
    REQUIRE(tracker.setDeadline("lost", 0.25));
    REQUIRE(tracker.advance("lost"));
    CHECK_FALSE(f.world.get("quests.deadline.lost"));
    const auto saved = f.world.toJson();
    REQUIRE(f.world.fromJson(saved));
    f.world.add("clock.day");
    f.world.setHour(0.0);
    tracker.expireDeadlines();
    CHECK(tracker.state("crypt") == rpg::QuestState::Active);
    CHECK(tracker.state("lost") == rpg::QuestState::Completed);
    f.world.setHour(0.25);
    tracker.expireDeadlines();
    tracker.expireDeadlines();
    f.scene.events().update();
    CHECK(std::count(f.events.begin(), f.events.end(), "failed crypt") == 1);
    CHECK(tracker.state("crypt") == rpg::QuestState::Failed);
    CHECK_FALSE(f.world.flag("crypt.done"));
    CHECK_FALSE(f.world.get("quests.deadline.crypt"));
    CHECK_FALSE(tracker.setDeadline("crypt", 1));
}
