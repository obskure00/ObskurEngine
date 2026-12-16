#include "core/log.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

using namespace obskur;

TEST_CASE("the log keeps a numbered history that the console filters") {
    log::clearHistory();
    const std::uint64_t before = log::lastSeq();
    log::info("console test: loaded map {}", "demo_m8");
    log::warn("console test: missing sound {}", "door.wav");
    log::error("console test: shader {} failed", "water");

    const auto all = log::history(before);
    REQUIRE(all.size() == 3);
    CHECK(all[0].seq == before + 1);
    CHECK(all[2].seq == log::lastSeq());
    CHECK(all[1].level == log::Level::Warn);
    CHECK(all[2].text == "console test: shader water failed");
    CHECK(log::history(before + 2).size() == 1);

    log::Filter f;
    CHECK(f.matches(all[0]));
    f.info = false;
    CHECK_FALSE(f.matches(all[0]));
    CHECK(f.matches(all[1]));
    f.text = "SOUND";
    CHECK(f.matches(all[1]));  // case-insensitive
    CHECK_FALSE(f.matches(all[2]));
    f.error = false;
    f.warn = false;
    CHECK_FALSE(f.matches(all[1]));

    log::clearHistory();
    CHECK(log::history(before).empty());
    log::info("console test: after clear");
    CHECK(log::history(before).size() == 1);
    CHECK(log::lastSeq() == before + 4);
}

TEST_CASE("the history keeps the last kHistory messages") {
    log::clearHistory();
    const std::uint64_t before = log::lastSeq();
    for (std::size_t i = 0; i < log::kHistory + 5; ++i) log::write(log::Level::Info, "x");
    const auto kept = log::history(before);
    CHECK(kept.size() == log::kHistory);
    CHECK(kept.front().seq == before + 6);
    log::clearHistory();
}
