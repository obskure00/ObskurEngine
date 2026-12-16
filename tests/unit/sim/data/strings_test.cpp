#include "sim/assets/vfs.hpp"
#include "sim/data/strings.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::data::Strings;

constexpr const char* kTable = "key,en,de\n"
                               "menu.start,Start,Starten\n"
                               "menu.quit,\"Quit, now\",\"Beenden, \"\"sofort\"\"\"\n"
                               "# a comment line\n"
                               "menu.note,\"two\nlines\",\n"
                               "greet,\"Hello, {name}!\",\"Hallo, {name}!\"\n";

std::vector<std::string> issueTexts(const Strings& s) {
    std::vector<std::string> out;
    for (const auto& i : s.issues()) out.push_back(i.text());
    return out;
}

} // namespace

TEST_CASE("string tables: CSV cells, quotes, line breaks and comments") {
    Strings s;
    s.addCsv(kTable, "strings/menu.csv");
    CHECK(s.issues().empty());
    REQUIRE(s.locales() == std::vector<std::string>{"en", "de"});
    CHECK(s.locale() == "en");
    CHECK(s.fallbackLocale() == "en");
    CHECK(s.tr("menu.start") == "Start");
    CHECK(s.tr("menu.quit") == "Quit, now");
    CHECK(s.tr("menu.note") == "two\nlines");
    CHECK(s.keys() == std::vector<std::string>{"greet", "menu.note", "menu.quit", "menu.start"});
    CHECK(s.tr("greet", {{"name", "Mira"}}) == "Hello, Mira!");
}

TEST_CASE("string tables: switching the locale, fallback and the missing-key report") {
    Strings s;
    s.addCsv(kTable, "strings/menu.csv");
    const auto v = s.version();
    CHECK_FALSE(s.setLocale("fr"));
    CHECK(s.version() == v);
    REQUIRE(s.setLocale("de"));
    CHECK(s.version() != v);
    CHECK(s.tr("menu.start") == "Starten");
    CHECK(s.tr("menu.quit") == "Beenden, \"sofort\"");
    // An empty cell falls back to the fallback locale.
    CHECK(s.tr("menu.note") == "two\nlines");
    CHECK(s.untranslated("de") == std::vector<std::string>{"menu.note"});
    CHECK(s.untranslated("en").empty());
    // A key no table has comes back as itself and is reported.
    CHECK(s.missingKeys().empty());
    CHECK(s.tr("menu.nothing") == "menu.nothing");
    CHECK(s.missingKeys().contains("menu.nothing"));
}

TEST_CASE("string tables: problems come with file and line") {
    Strings s;
    s.addCsv("key,en\na,A\n,orphan\na,again\nb,\"open\n", "strings/bad.csv");
    const auto issues = issueTexts(s);
    REQUIRE(issues.size() == 3);
    CHECK(issues[0] == "strings/bad.csv:5: unclosed quote");
    CHECK(issues[1] == "strings/bad.csv:3: a row without a key");
    CHECK(issues[2] == "strings/bad.csv:4: duplicate key a (first at strings/bad.csv:2)");

    Strings t;
    t.addCsv("id,en\nx,y\n", "strings/header.csv");
    REQUIRE(t.issues().size() == 1);
    CHECK(t.issues()[0].text() == "strings/header.csv:1: the header is key,<locale>,...");
}

TEST_CASE("string tables: key references, the active table and cooked JSON") {
    Strings s;
    s.addCsv(kTable, "strings/menu.csv");
    CHECK(obskur::tr("menu.start") == "menu.start"); // no active table
    obskur::data::setActiveStrings(&s);
    CHECK(obskur::localise("@menu.start") == "Start");
    CHECK(obskur::localise("menu.start") == "menu.start");
    CHECK(obskur::localise("@@home") == "@home");
    CHECK(obskur::localise("@ not a key") == "@ not a key");
    CHECK(obskur::isKeyRef("@menu.quit"));
    CHECK_FALSE(obskur::isKeyRef("@"));
    REQUIRE(s.setLocale("de"));
    CHECK(obskur::tr("menu.start") == "Starten");
    obskur::data::setActiveStrings(nullptr);

    Strings cooked;
    cooked.addCooked("de", s.cookedJson("de"), "strings/de.json");
    CHECK(cooked.locales() == std::vector<std::string>{"de"});
    CHECK(cooked.tr("menu.quit") == "Beenden, \"sofort\"");
    CHECK(cooked.find("de", "menu.note") == nullptr); // an empty cell is not cooked
}

TEST_CASE("string tables: loading a folder, locale fonts and reloading a changed table") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "strings_load";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "strings");
    const auto write = [&](const char* path, const std::string& text) {
        const auto file = dir / path;
        const bool existed = std::filesystem::exists(file);
        const auto before =
            existed ? std::filesystem::last_write_time(file) : std::filesystem::file_time_type{};
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        if (existed) std::filesystem::last_write_time(file, before + std::chrono::seconds(2));
    };
    write("strings/menu.csv", kTable);
    write("strings/locales.json",
          R"({"en": {"name": "English"}, "de": {"name": "Deutsch", "font": "ui/latin1.json"}})");
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    Strings s;
    s.load(vfs);
    CHECK(s.issues().empty());
    CHECK(s.info("de").name == "Deutsch");
    CHECK(s.info("de").font == "ui/latin1.json");
    CHECK(s.info("en").font.empty());
    REQUIRE(s.setLocale("de"));
    CHECK(s.reloadChanged(vfs).empty());

    write("strings/menu.csv", "key,en,de\nmenu.start,Begin,Beginnen\n");
    CHECK(s.reloadChanged(vfs) == std::vector<std::string>{"strings/menu.csv"});
    CHECK(s.locale() == "de"); // kept across the reload
    CHECK(s.tr("menu.start") == "Beginnen");
    CHECK_FALSE(s.contains("menu.quit"));
}
