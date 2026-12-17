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
    }
    const auto stats = parseManifest(R"({"startMap":"map","systems":{"stats":true}})");
    REQUIRE(stats);
    CHECK(stats->systems.stats);
    CHECK_FALSE(stats->systems.statuses);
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
    reject(R"({"stat":true})", "systems.stat: unknown system");
    reject(R"({"stats":1})", "systems.stats: expected boolean");
    reject(R"({"statuses":"no"})", "systems.statuses: expected boolean");
    reject(R"({"statuses":true})", "systems.statuses requires systems.stats");
    reject(R"({"stats":false,"statuses":true})", "systems.statuses requires systems.stats");
}
