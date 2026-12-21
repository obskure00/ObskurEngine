#include "core/local_file.hpp"
#include "rpg/save/campaign.hpp"
#include "rpg/save/save.hpp"

#include <doctest/doctest.h>
#include <fstream>
#include <ostream>

namespace {
namespace fs = std::filesystem;
using namespace obskur;
using Json = nlohmann::json;

TEST_CASE("campaign generations verify contents and never rotate damage over good backups") {
    const auto root = fs::temp_directory_path() / "obskur_tests" / "campaign_files";
    fs::remove_all(root);
    const auto file = root / "slot1.json";
    auto write = [&](int n) {
        return rpg::writeCampaign(file, "sedge",
                                  {{"version", 3},
                                   {"party", Json::array()},
                                   {"world", "{}"},
                                   {"map", "start.tmj"},
                                   {"encounters", Json::array()},
                                   {"n", n}});
    };
    auto read = [&](int generation) { return rpg::readGeneration(file, "sedge", generation); };
    CHECK_FALSE(read(-1));
    CHECK_FALSE(read(3));
    CHECK_FALSE(read(0));
    for (int i = 1; i <= 4; ++i) REQUIRE(write(i));
    for (int i = 0; i < 3; ++i) {
        auto doc = read(i);
        REQUIRE(doc);
        CHECK(doc->at("n") == 4 - i);
    }
    CHECK_FALSE(rpg::readGeneration(file, "other", 0));
    CHECK_FALSE(rpg::readGeneration(file, "", 0));
    const auto original = readLocalText(file);
    REQUIRE(original);
    auto doc = Json::parse(*original);
    doc["profile"] = Json::array();
    std::ofstream(file) << doc;
    CHECK_FALSE(read(0));
    CHECK_FALSE(write(5));
    doc = Json::parse(*original);
    doc["world"] = "changed";
    std::ofstream(file) << doc;
    CHECK_FALSE(read(0));
    doc.erase("checksum");
    std::ofstream(file) << doc;
    CHECK_FALSE(read(0));
    REQUIRE(write(5));
    REQUIRE(read(1));
    CHECK(read(1)->at("n") == 3);
    const auto backup = rpg::generationPath(file, 1);
    fs::create_directory(backup.string() + ".tmp");
    CHECK_FALSE(write(6));
    REQUIRE(read(0));
    CHECK(read(0)->at("n") == 5);
    REQUIRE(read(1));
    CHECK(read(1)->at("n") == 3);
    fs::remove_all(root);
}

TEST_CASE("campaign profile paths and unsupported migrations fail closed") {
    CHECK(rpg::validProfile(""));
    CHECK(rpg::validProfile("character_2-abc"));
    CHECK(rpg::validProfile(std::string(32, 'a')));
    for (const auto& id :
         std::vector<std::string>{"A", "a/b", "..", "a\\b", "u:v", "a b", std::string(33, 'a')})
        CHECK_FALSE(rpg::validProfile(id));
    auto root = fs::temp_directory_path() / "obskur_tests" / "campaign_versions";
    fs::remove_all(root);
    fs::create_directories(root);
    const auto file = root / "slot1.json";
    const std::string future = R"({"version":4,"map":"later.tmj"})";
    std::ofstream(file) << future;
    CHECK_FALSE(rpg::readGeneration(file, "", 0));
    CHECK_FALSE(rpg::writeCampaign(file, "",
                                   {{"version", 3},
                                    {"party", Json::array()},
                                    {"world", "{}"},
                                    {"map", "start.tmj"},
                                    {"encounters", Json::array()}}));
    CHECK(readLocalText(file) == future);
    CHECK_FALSE(fs::exists(rpg::generationPath(file, 1)));
    std::ofstream(file) << R"({"version":2,"map":"legacy.tmj","party":[],"world":"{}"})";
    CHECK_FALSE(rpg::readGeneration(file, "sedge", 0));
    const auto old = rpg::readGeneration(file, "", 0);
    REQUIRE(old);
    CHECK(old->at("version") == 3);
    CHECK(old->at("encounters").empty());
    fs::remove_all(root);
}
} // namespace
