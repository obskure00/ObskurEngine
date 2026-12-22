// `obskur_cook ink` (roadmap M14.1): which files are stories, where their JSON goes, and the
// inklecate arguments. Running inklecate itself is left to people with it installed; the
// committed fixture JSON is checked by the Ink runtime tests.

#include "tools/cook/ink_cook.hpp"
#include "tools/cook/scratch_directory.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace fs = std::filesystem;

TEST_CASE("cook ink: INCLUDE lines, JSON paths and arguments") {
    CHECK(obskur::cook::inkIncludes("INCLUDE common.ink\n  INCLUDE   town/mira.ink  \r\n"
                                    "-> start\n// INCLUDE no.ink\nINCLUDE\n") ==
          std::vector<std::string>{"common.ink", "town/mira.ink"});
    CHECK(obskur::cook::inkJsonPath("dialogue/mira.ink") == fs::path("dialogue/mira.ink.json"));
    CHECK(obskur::cook::inklecateArgs("a/b.ink", "a/b.ink.json") ==
          std::vector<std::string>{"-o", fs::path("a/b.ink.json").string(),
                                   fs::path("a/b.ink").string()});
}

TEST_CASE("cook ink: included files are compiled with their story, not on their own") {
    const fs::path dir = fs::temp_directory_path() / "obskur_tests" / "cook_ink";
    fs::remove_all(dir);
    fs::create_directories(dir / "town");
    std::ofstream(dir / "main.ink") << "INCLUDE town/mira.ink\nINCLUDE shared.ink\n-> mira\n";
    std::ofstream(dir / "town" / "mira.ink") << "=== mira ===\nHello.\n-> END\n";
    std::ofstream(dir / "shared.ink") << "=== shared ===\n-> END\n";
    std::ofstream(dir / "side.ink") << "Side story.\n";
    std::ofstream(dir / "notes.txt") << "INCLUDE side.ink\n"; // not an .ink file
    CHECK(obskur::cook::findInkStories(dir) ==
          std::vector<fs::path>{dir / "main.ink", dir / "side.ink"});
    CHECK(obskur::cook::findInkStories(dir / "shared.ink") ==
          std::vector<fs::path>{dir / "shared.ink"});
}

TEST_CASE(
    "cook check: nested checks own different temporary directories and clean only their own") {
    obskur::cook::ScratchDirectory first;
    REQUIRE(first.create());
    const auto path = first.path();
    REQUIRE(path.is_absolute());
    std::ofstream(path / "keep") << "first";
    CHECK_FALSE(first.create());
    CHECK(first.path() == path);

    fs::path secondPath;
    {
        obskur::cook::ScratchDirectory second;
        REQUIRE(second.create());
        secondPath = second.path();
        REQUIRE(secondPath != path);
        REQUIRE(fs::is_directory(secondPath));
        std::ofstream(secondPath / "keep") << "second";
    }
    CHECK_FALSE(fs::exists(secondPath));
    CHECK(fs::exists(path / "keep"));
}
