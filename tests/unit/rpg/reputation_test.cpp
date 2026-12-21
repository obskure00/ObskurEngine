#include "rpg/records.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/state/world_state.hpp"

#include <doctest/doctest.h>
#include <limits>
#include <ostream>

namespace {
using namespace obskur;
std::optional<rpg::Reputation> buildRules(const std::string& rules, std::string& why,
                                          const std::string& shops = "{}",
                                          const std::string& quests = "{}") {
    data::Records records;
    rpg::registerRecords(records);
    const std::map<std::string, std::string, std::less<>> files{
        {"data/factions", R"({"guild":{},"crown":{}})"},
        {"data/standing_rules", rules},
        {"data/shops", shops},
        {"data/quest_stages", quests},
        {"data/npcs",
         R"({"porter":{"travelPrefab":"p.json","schedule":"0-24 a.tmj#start work"}})"}};
    data::RecordSource source;
    source.list = [&](std::string_view folder) {
        std::vector<std::string> paths;
        if (files.contains(folder)) paths.push_back(std::string(folder) + "/base.json");
        return paths;
    };
    source.read = [&](std::string_view file) {
        return files.at(std::string(file.substr(0, file.rfind('/'))));
    };
    REQUIRE(records.load(source).empty());
    return rpg::Reputation::build(records, why);
}

TEST_CASE("reputation validates thresholds, reactions, visitors and consumer conditions") {
    std::string why;
    auto reject = [&](const char* rules, const char* issue) {
        CHECK_FALSE(buildRules(rules, why));
        CHECK_MESSAGE(why.find(issue) != std::string::npos, why);
    };
    CHECK_FALSE(buildRules("{}", why, R"({"inn":{"priceFlag":"modules.reputation.met.gone"}})"));
    CHECK(why.find("unknown condition") != std::string::npos);
    reject(R"({"a":{"faction":"other"}})", "unknown faction");
    reject(R"({"a":{"faction":"guild","minimum":0.5}})", "minimum");
    reject(R"({"a":{"faction":"guild","minimum":101}})", "minimum");
    reject(R"({"a":{"faction":"guild","minimum":-101}})", "minimum");
    reject(R"({"a":{"faction":"guild","visitor":"lost"}})", "regional visitor");
    reject(R"({"a":{"faction":"guild","companion":"ada"}})", "approval and objection");
    reject(R"({"a":{"faction":"guild","approval":"yes"}})", "missing companion");
    reject(
        R"({"a":{"faction":"guild","visitor":"porter"},"b":{"faction":"guild","visitor":"porter"}})",
        "duplicate visitor");
    reject(
        R"({"a":{"faction":"guild","companion":"ada","approval":"y","objection":"n"},"b":{"faction":"guild","companion":"ada","approval":"y","objection":"n"}})",
        "duplicate companion");
    CHECK_FALSE(
        buildRules("{}", why, R"({"inn":{"stock":"tea if flag:modules.reputation.met.gone"}})"));
    CHECK(why.find("unknown condition") != std::string::npos);
    CHECK_FALSE(buildRules("{}", why, "{}",
                           R"({"q.a":{"objectives":"flag modules.reputation.score.guild"}})"));
    CHECK(why.find("unknown condition") != std::string::npos);
}

TEST_CASE("reputation saturates without overflow and gates only the named actors") {
    std::string why;
    auto rep = buildRules(
        R"({"peace":{"faction":"guild","minimum":-10,"companion":"ada","approval":"yes","objection":"no","visitor":"porter"}})",
        why);
    REQUIRE_MESSAGE(rep, why);
    rpg::WorldState w;
    CHECK_FALSE(rpg::Reputation::hasState(w));
    CHECK(rep->compatible(w));
    rep->initialize(w);
    CHECK(rpg::Reputation::hasState(w));
    CHECK(rep->standing(w, "guild").value() == 0);
    CHECK_FALSE(rep->standing(w, "other"));
    CHECK_FALSE(rep->change(w, "other", 1));
    CHECK(rep->change(w, "guild", -10));
    CHECK(rep->present(w, "porter"));
    CHECK(w.flag("modules.reputation.met.peace"));
    CHECK(rep->reaction(w, "ada") == "yes");
    CHECK(rep->change(w, "guild", std::numeric_limits<std::int64_t>::min()));
    CHECK(rep->standing(w, "guild").value() == -100);
    CHECK(rep->standing(w, "crown").value() == 0);
    CHECK_FALSE(rep->present(w, "porter"));
    CHECK(rep->present(w, "other"));
    CHECK_FALSE(w.flag("modules.reputation.met.peace"));
    CHECK(rep->reaction(w, "ada") == "no");
    CHECK(rep->reaction(w, "other").empty());
    CHECK(rep->change(w, "guild", std::numeric_limits<std::int64_t>::max()));
    CHECK(rep->standing(w, "guild").value() == 100);
    CHECK(rep->compatible(w));
    CHECK(rep->change(w, "guild", 1));
    CHECK(rep->standing(w, "guild").value() == 100);
    w.setFlag("modules.reputation.met.peace", false);
    CHECK_FALSE(rep->compatible(w));
    CHECK_FALSE(rep->change(w, "guild", 1));
    CHECK(rep->standing(w, "guild").value() == 100);
    rep->initialize(w);
    for (auto key : {"modules.reputation.met.fake", "modules.reputation.score.guild",
                     "modules.reputation.unknown"}) {
        w.set(key, std::string("invalid"));
        CHECK_FALSE(rep->compatible(w));
        w.erase(key);
    }
    w.set("modules.reputation.score.removed", std::int64_t{1});
    CHECK_FALSE(rep->compatible(w));
}
} // namespace
