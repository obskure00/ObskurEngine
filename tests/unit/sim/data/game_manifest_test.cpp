#include "sim/data/game_manifest.hpp"

#include <doctest/doctest.h>
#include <ostream>

using obskur::parseManifest;

TEST_CASE("project systems are explicit and preserve old project defaults") {
    for (auto fields :
         {R"("custom":true)", R"("systems":{})", R"("systems":{"statuses":false,"stats":false})"}) {
        auto manifest = parseManifest(std::string(R"({"startMap":"map",)") + fields + "}");
        REQUIRE(manifest);
        CHECK_FALSE(manifest->systems.stats);
        CHECK_FALSE(manifest->systems.statuses);
        CHECK_FALSE(manifest->systems.combat);
        CHECK_FALSE(manifest->systems.actors);
        CHECK_FALSE(manifest->systems.reputation);
        CHECK_FALSE(manifest->systems.crafting);
    }
    auto craft = parseManifest(R"({"startMap":"map","systems":{"crafting":true}})");
    REQUIRE(craft);
    CHECK(craft->systems.crafting);
    CHECK(craft->systems.usesRecords());
    CHECK_FALSE(craft->systems.stats);
    auto rep = parseManifest(R"({"startMap":"map","systems":{"reputation":true}})");
    REQUIRE(rep);
    CHECK(rep->systems.reputation);
    CHECK_FALSE(rep->systems.combat);
    CHECK_FALSE(rep->systems.stats);
    const auto stats = parseManifest(R"({"startMap":"map","systems":{"stats":true}})");
    REQUIRE(stats);
    CHECK(stats->systems.stats);
    CHECK_FALSE(stats->systems.statuses);
    CHECK_FALSE(stats->systems.skills);
    auto skills = parseManifest(R"({"startMap":"map","systems":{"skills":true,"stats":true}})");
    REQUIRE(skills);
    CHECK(skills->systems.skills);
    CHECK_FALSE(skills->systems.combat);
    const auto both =
        parseManifest(R"({"systems":{"statuses":true,"stats":true},"startMap":"map"})");
    REQUIRE(both);
    CHECK(both->systems.stats);
    CHECK(both->systems.statuses);
}

TEST_CASE("project systems reject invalid types, unknown names and missing dependencies") {
    auto reject = [](std::string systems, std::string expected) {
        std::string why;
        CHECK_FALSE(parseManifest(R"({"startMap":"map","systems":)" + systems + "}", &why));
        CHECK(why == expected);
    };
    for (auto input : {"true", "null", "[]", "42"}) reject(input, "systems: expected object");
    reject(R"({"actors":true})", "systems.actors requires systems.combat");
    reject(R"({"actors":1})", "systems.actors: expected boolean");
    reject(R"({"combat":true})", "systems.combat requires systems.stats");
    reject(R"({"combat":1})", "systems.combat: expected boolean");
    reject(R"({"crafting":1})", "systems.crafting: expected boolean");
    reject(R"({"reputation":"on"})", "systems.reputation: expected boolean");
    reject(R"({"skills":true})", "systems.skills requires systems.stats");
    reject(R"({"skills":1})", "systems.skills: expected boolean");
    reject(R"({"stat":true})", "systems.stat: unknown system");
    reject(R"({"stats":1})", "systems.stats: expected boolean");
    reject(R"({"statuses":"no"})", "systems.statuses: expected boolean");
    reject(R"({"statuses":true})", "systems.statuses requires systems.stats");
    reject(R"({"stats":false,"statuses":true})", "systems.statuses requires systems.stats");
}

TEST_CASE("worldViewWidth opts in to independent art framing") {
    auto legacy = parseManifest(R"({"startMap":"map","resolution":[640,360]})");
    REQUIRE(legacy);
    CHECK(legacy->worldViewWidth == 0);
    for (auto width : {1, 240, 4096}) {
        auto manifest =
            parseManifest(R"({"startMap":"map","worldViewWidth":)" + std::to_string(width) + "}");
        REQUIRE(manifest);
        CHECK(manifest->worldViewWidth == width);
    }
    for (auto bad : {"0", "-1", "1.5", "false", "null", "[]", "4097", "4294967536", R"("240")"}) {
        std::string why;
        CHECK_FALSE(
            parseManifest(std::string(R"({"startMap":"map","worldViewWidth":)") + bad + "}", &why));
        CHECK(why == "worldViewWidth: expected an integer from 1 to 4096");
    }
}

TEST_CASE("native art density is bounded and keeps the base world texture within budget") {
    auto dense = parseManifest(R"({"startMap":"map","worldViewWidth":1024,"artPixelsPerUnit":4})");
    REQUIRE(dense);
    CHECK(dense->artPixelsPerUnit == 4);
    for (auto bad : {"-1", "0", "5", "3.5", "null", "true", R"("2")", "4294967297"}) {
        std::string why;
        CHECK_FALSE(parseManifest(
            std::string(R"({"startMap":"map","artPixelsPerUnit":)") + bad + "}", &why));
        CHECK(why == "artPixelsPerUnit: expected an integer from 1 to 4");
    }
    std::string why;
    CHECK_FALSE(
        parseManifest(R"({"startMap":"map","worldViewWidth":1025,"artPixelsPerUnit":4})", &why));
    CHECK(why == "worldViewWidth * artPixelsPerUnit exceeds 4096");
}

TEST_CASE("terrain seed is optional and accepts the entire uint32 range") {
    const auto legacy = parseManifest(R"({"startMap":"map"})");
    REQUIRE(legacy);
    CHECK(legacy->terrainSeed == 0);
    const auto highest = parseManifest(R"({"startMap":"map","terrainSeed":4294967295})");
    REQUIRE(highest);
    CHECK(highest->terrainSeed == 4294967295u);
    for (auto value : {"-1", "4294967296", "1.5", "true", "null", R"("0")"}) {
        std::string why;
        CHECK_FALSE(
            parseManifest(std::string(R"({"startMap":"map","terrainSeed":)") + value + "}", &why));
        CHECK(why.find("terrainSeed") != std::string::npos);
    }
}

TEST_CASE("training needs the stock title flow and defaults off") {
    auto basic = obskur::parseManifest(R"({"startMap":"arena.tmj"})");
    REQUIRE(basic);
    CHECK_FALSE(basic->training);
    auto enabled =
        obskur::parseManifest(R"({"startMap":"arena.tmj","training":true,"titleScreen":true})");
    REQUIRE(enabled);
    CHECK(enabled->training);
    for (auto text : {R"({"startMap":"arena.tmj","training":true})",
                      R"({"startMap":"arena.tmj","training":1,"titleScreen":true})"}) {
        std::string why;
        CHECK_FALSE(obskur::parseManifest(text, &why));
        CHECK(why.find("training") != std::string::npos);
    }
}
