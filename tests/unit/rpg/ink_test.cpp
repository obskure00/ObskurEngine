// The Ink runtime (roadmap M14.1): tests/fixtures/ink/mira.ink, compiled by inklecate 1.2.1 into
// the committed mira.ink.json, run through choices, world-state binding both ways, external
// functions and tags.

#include "rpg/dialogue/ink.hpp"
#include "rpg/state/world_state.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using obskur::rpg::InkRunner;
using obskur::rpg::InkStory;
using obskur::rpg::InkValue;

namespace {

std::string readFixture(const char* name) {
    const auto path =
        std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures" / "ink" / name;
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::shared_ptr<InkStory> mira() {
    std::string error;
    auto story = InkStory::fromJson(readFixture("mira.ink.json"), &error);
    REQUIRE_MESSAGE(story != nullptr, error);
    return story;
}

std::vector<std::string> texts(const std::vector<obskur::rpg::InkChoice>& choices) {
    std::vector<std::string> out;
    for (const auto& c : choices) out.push_back(c.text);
    return out;
}

// Binds the two externals: the inventory is a map, give_item adds to it.
void bindItems(InkRunner& runner, std::map<std::string, std::int64_t>& bag) {
    runner.bind("has_item", [&bag](std::span<const InkValue> args) -> std::optional<InkValue> {
        REQUIRE(args.size() == 1);
        const auto it = bag.find(std::get<std::string>(args[0]));
        return InkValue{it != bag.end() && it->second > 0};
    });
    runner.bind("give_item", [&bag](std::span<const InkValue> args) -> std::optional<InkValue> {
        REQUIRE(args.size() == 2);
        bag[std::get<std::string>(args[0])] += std::get<std::int64_t>(args[1]);
        return std::nullopt;
    });
}

} // namespace

TEST_CASE("ink: tags split into keys and values, and names map to world keys") {
    using obskur::rpg::splitTag;
    CHECK(splitTag("speaker:mira") ==
          std::pair<std::string_view, std::string_view>{"speaker", "mira"});
    CHECK(splitTag(" portrait : smile ") ==
          std::pair<std::string_view, std::string_view>{"portrait", "smile"});
    CHECK(splitTag("auto") == std::pair<std::string_view, std::string_view>{"auto", ""});
    const std::vector<std::string> tags{"speaker:mira", "auto"};
    CHECK(obskur::rpg::tagValue(tags, "speaker") == "mira");
    CHECK(obskur::rpg::tagValue(tags, "auto") == "");
    CHECK_FALSE(obskur::rpg::tagValue(tags, "sfx").has_value());
    CHECK(obskur::rpg::inkNameToKey("quest__stage") == "quest.stage");
    CHECK(obskur::rpg::inkNameToKey("met_mira") == "met_mira");
    CHECK(obskur::rpg::keyToInkName("a.b.c") == "a__b__c");
}

TEST_CASE("ink: a story loads with its variables and externals, and bad input does not") {
    const auto story = mira();
    CHECK(story->variables() ==
          std::vector<std::string>{"gold", "quest__stage", "met_mira", "mood"});
    CHECK(story->externals() == std::vector<std::string>{"give_item", "has_item"});
    // A byte-order mark in front is skipped.
    CHECK(InkStory::fromJson("\xEF\xBB\xBF" + readFixture("mira.ink.json")) != nullptr);
    std::string error;
    CHECK(InkStory::fromJson("{ not json", &error) == nullptr);
    CHECK(error == "not an .ink.json document");
    CHECK(InkStory::fromJson(R"({"hello": 1})", &error) == nullptr);
}

TEST_CASE("ink: lines with tags, choices with tags, and a purchase through an external") {
    const auto story = mira();
    InkRunner runner(story);
    std::map<std::string, std::int64_t> bag;
    bindItems(runner, bag);

    REQUIRE(runner.canContinue());
    const auto first = runner.next();
    CHECK(first.text == "Good morning, traveller.");
    CHECK(first.tags ==
          std::vector<std::string>{"speaker:mira", "portrait:smile", "id:town_mira_01"});
    CHECK(runner.get("met_mira") == InkValue{true});
    // The rest of the knot is choices.
    while (runner.canContinue()) runner.next();
    auto choices = runner.choices();
    REQUIRE(texts(choices) ==
            std::vector<std::string>{"Ask about the crypt", "Buy a potion (5 gold)", "Leave"});
    CHECK(choices[1].tags == std::vector<std::string>{"price:5"});

    REQUIRE(runner.choose(1));
    CHECK(runner.next().text == "Here you are.");
    CHECK(bag["potion"] == 1);
    CHECK(runner.get("gold") == InkValue{std::int64_t{5}});
    while (runner.canContinue()) runner.next();
    // Back in town; once bought, the potion is gone from the choices (a once-only choice).
    choices = runner.choices();
    CHECK(texts(choices) == std::vector<std::string>{"Ask about the crypt", "Leave"});
    CHECK_FALSE(runner.choose(7));
    REQUIRE(runner.choose(1));
    const auto bye = runner.next();
    CHECK(bye.text == "Farewell.");
    CHECK(bye.tags == std::vector<std::string>{"speaker:mira", "auto"});
    CHECK(runner.done());
    CHECK(runner.error().empty());
}

TEST_CASE("ink: temporary external strings survive repeated calls on the same line") {
    // {short_name()} and {description()}. Then another call on the next line.
    std::string error;
    auto story = InkStory::fromJson(
        R"ink({"inkVersion":21,"root":[["ev",{"x()":"short_name"},"out","/ev","^ and ",
              "ev",{"x()":"description"},"out","/ev","^.","\n","ev",{"x()":"short_name"},
              "out","/ev","\n","end",["done",{"#n":"g-0"}],null],"done",null],"listDefs":{}})ink",
        &error);
    REQUIRE_MESSAGE(story != nullptr, error);
    for (const std::string name : {"Inn seal", "Key"}) {
        InkRunner runner(story);
        runner.bind("short_name", [name](auto) { return InkValue{name}; });
        runner.bind("description", [](auto) { return InkValue{std::string(160, 'x')}; });
        CHECK(runner.next().text == name + " and " + std::string(160, 'x') + ".");
        CHECK(runner.next().text == name);
        CHECK(runner.error().empty());
    }
}

TEST_CASE("ink: globals follow the world state both ways") {
    const auto story = mira();
    obskur::rpg::WorldState world;
    world.set("quest.stage", std::int64_t{1}); // copied into Ink on binding
    world.set("gold", 3.0);                     // a number: Ink's int takes it truncated
    std::vector<std::string> changes;
    InkRunner runner(story);
    runner.onVariableChanged = [&changes](std::string_view name, const InkValue&) {
        changes.emplace_back(name);
    };
    std::map<std::string, std::int64_t> bag{{"key", 1}};
    bindItems(runner, bag);
    runner.bindWorldState(world);
    CHECK(runner.get("quest__stage") == InkValue{std::int64_t{1}});
    CHECK(runner.get("gold") == InkValue{std::int64_t{3}});

    // Ink reads the stage: "You came back!" appears; with 3 gold there is no potion to buy.
    CHECK(runner.next().text == "Good morning, traveller.");
    CHECK(world.flag("met_mira")); // Ink → world
    CHECK(runner.next().text == "You came back!");
    while (runner.canContinue()) runner.next();
    CHECK(texts(runner.choices()) == std::vector<std::string>{"Ask about the crypt", "Leave"});

    // The world changes while the story runs: Ink sees it at once.
    world.set("gold", std::int64_t{50});
    CHECK(runner.get("gold") == InkValue{std::int64_t{50}});
    world.set("mood", std::string("cheerful"));
    CHECK(runner.get("mood") == InkValue{std::string("cheerful")});
    world.set("unrelated", true); // not an Ink variable: ignored

    // The crypt branch asks has_item and writes the stage and the mood back.
    REQUIRE(runner.choose(0));
    CHECK(runner.next().text == "The crypt lies north.");
    CHECK(runner.next().text == "You have the key already.");
    while (runner.canContinue()) runner.next();
    CHECK(world.integer("quest.stage") == 2);
    CHECK(world.text("mood") == "worried");
    CHECK(runner.done());
    CHECK(std::find(changes.begin(), changes.end(), "quest__stage") != changes.end());

    // Unbound, the two go their own ways.
    runner.unbindWorldState();
    world.set("gold", std::int64_t{1});
    CHECK(runner.get("gold") == InkValue{std::int64_t{50}});
}

TEST_CASE("ink: jumps to knots and stitches, sets, and runners keep their own variables") {
    const auto story = mira();
    InkRunner a(story);
    InkRunner b(story);
    std::map<std::string, std::int64_t> bag;
    bindItems(a, bag);
    bindItems(b, bag);
    REQUIRE(a.jump("shop"));
    CHECK(a.next().text == "The shop is closed.");
    CHECK(a.done());
    CHECK_FALSE(a.jump("nowhere"));

    CHECK(b.set("gold", InkValue{std::int64_t{99}}));
    CHECK(b.set("gold", InkValue{2.9})); // numbers convert to the variable's type
    CHECK(b.get("gold") == InkValue{std::int64_t{2}});
    CHECK_FALSE(b.set("gold", InkValue{std::string("lots")}));
    CHECK_FALSE(b.set("nothing", InkValue{true}));
    CHECK(a.get("gold") == InkValue{std::int64_t{10}});
    REQUIRE(b.jump("town.crypt"));
    CHECK(b.next().text == "The crypt lies north.");
    CHECK(b.next().text == "Find the key first.");
}
