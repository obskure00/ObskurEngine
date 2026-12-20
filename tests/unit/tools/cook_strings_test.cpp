#include "tools/cook/strings_cook.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

void writeFile(const std::filesystem::path& p, const std::string& text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}

std::string readFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

} // namespace

TEST_CASE("cook strings: references in scripts, data and Ink") {
    using Refs = std::vector<std::pair<std::string, int>>;
    CHECK(obskur::cook::findStringRefs("say(tr(\"intro.hello\"))\nlocal x = '@x'\n"
                                       "label = \"@menu.start\"\nfoo.tr(\"no\")",
                                       false) == Refs{{"intro.hello", 1}, {"menu.start", 3}});
    CHECK(obskur::cook::findStringRefs("Hello there. #speaker:mira #id:town_mira_01\n"
                                       "Bye. #id:town_mira_02",
                                       true) == Refs{{"town_mira_01", 1}, {"town_mira_02", 2}});
}

TEST_CASE("cook strings: missing and unused keys, empty cells and cooked output") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "cook_strings";
    std::filesystem::remove_all(dir);
    writeFile(dir / "strings" / "menu.csv", "key,en,de\n"
                                            "menu.start,Start,Starten\n"
                                            "menu.old,Old,Alt\n"
                                            "intro.hello,Hello,\n");
    writeFile(dir / "scripts" / "intro.lua", "say(tr(\"intro.hello\"))\nsay(\"@intro.bye\")\n");
    writeFile(dir / "data" / "ui.json", "{\"label\": \"@menu.start\"}\n");

    const auto tables = obskur::cook::findStringTables({(dir / "strings").string()});
    REQUIRE(tables.size() == 1);
    obskur::data::Strings strings;
    const auto report = obskur::cook::checkStrings(
        strings, tables, {(dir / "scripts").string(), (dir / "data").string()});
    CHECK(report.issues.empty());
    CHECK(report.untranslated.at("de") == std::vector<std::string>{"intro.hello"});
    REQUIRE(report.missing.size() == 1);
    REQUIRE(report.missing.contains("intro.bye"));
    CHECK(report.missing.at("intro.bye").front().ends_with("intro.lua:2"));
    CHECK(report.unused == std::vector<std::string>{"menu.old"});
    CHECK_FALSE(report.ok(false)); // a missing key fails

    // Without the broken reference it passes, unless empty cells count (strict).
    writeFile(dir / "scripts" / "intro.lua", "say(tr(\"intro.hello\"))\n");
    obskur::data::Strings again;
    const auto fixed = obskur::cook::checkStrings(again, tables, {(dir / "scripts").string()});
    CHECK(fixed.ok(false));
    CHECK_FALSE(fixed.ok(true));

    REQUIRE(obskur::cook::writeCookedStrings(again, dir / "cooked"));
    CHECK(readFile(dir / "cooked" / "de.json") ==
          "{\n  \"menu.old\": \"Alt\",\n  \"menu.start\": \"Starten\"\n}\n");
    CHECK(std::filesystem::exists(dir / "cooked" / "en.json"));
}

TEST_CASE("cook strings reports unreadable tables and scans instead of treating them as empty") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "strings_unreadable";
    std::filesystem::create_directories(dir);
    obskur::data::Strings strings;
    const auto report =
        obskur::cook::checkStrings(strings, {dir}, {(dir / "missing.lua").string()});
    CHECK_FALSE(report.ok(false));
    REQUIRE(report.issues.size() == 2);
    CHECK(report.issues.front().ends_with(dir.generic_string()));
    CHECK(report.issues.back().ends_with("missing.lua"));
}

TEST_CASE("cook strings validates names before writing and preserves blocked outputs") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "locale_retry";
    std::filesystem::remove_all(dir);
    const auto out = dir / "cooked";
    writeFile(out / "en.json", "keep");
    obskur::data::Strings invalid;
    invalid.addCsv("key,en,folder/name\nexample,new,new\n", "bad.csv");
    CHECK_FALSE(obskur::cook::writeCookedStrings(invalid, out));
    CHECK(readFile(out / "en.json") == "keep");
    obskur::data::Strings valid;
    valid.addCsv("key,en,pt-BR\nexample,hello,oi\n", "ok.csv");
    std::filesystem::create_directory(out / "en.json.tmp");
    CHECK_FALSE(obskur::cook::writeCookedStrings(valid, out));
    CHECK(readFile(out / "en.json") == "keep");
    std::filesystem::remove(out / "en.json.tmp");
    CHECK(obskur::cook::writeCookedStrings(valid, out));
    CHECK(readFile(out / "en.json").find("hello") != std::string::npos);
    CHECK(readFile(out / "pt-BR.json").find("oi") != std::string::npos);
}
