#include "tools/cook/aseprite_cook.hpp"

#include "sim/assets/image.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace obskur::cook;

TEST_CASE("cook aseprite: layer listing and the export runs") {
    CHECK(listLayersArgs("hero.aseprite") ==
          std::vector<std::string>{"-b", "--list-layers", "hero.aseprite"});
    CHECK(parseLayerList("body\r\n  @normal \n\n@depth") ==
          std::vector<std::string>{"body", "@normal", "@depth"});
    CHECK(parseLayerList("").empty());

    const auto runs = asepriteRuns("hero.aseprite", {"body", "@normal", "@depth"});
    REQUIRE(runs.size() == 3);
    CHECK(runs[0].output == "hero.png");
    CHECK(runs[0].args == std::vector<std::string>{
                              "-b", "--ignore-layer", "@normal", "--ignore-layer", "@emissive",
                              "--ignore-layer", "@depth", "hero.aseprite", "--sheet", "hero.png",
                              "--sheet-type", "horizontal", "--data", "hero.json", "--format",
                              "json-array", "--list-tags", "--list-slices", "--list-layers"});
    CHECK(runs[1].output == "hero@normal.png");
    CHECK(runs[1].args == std::vector<std::string>{"-b", "--layer", "@normal", "hero.aseprite",
                                                   "--sheet", "hero@normal.png", "--sheet-type",
                                                   "horizontal"});
    CHECK(runs[2].output == "hero@depth.png");

    // Without material layers there is only the albedo run.
    CHECK(asepriteRuns("tree.ase", {"trunk", "leaves"}).size() == 1);
    CHECK(asepriteRuns("tree.ase", {})[0].output == "tree.png");
}

TEST_CASE("cook aseprite: shell quoting and finding sources") {
#if defined(_WIN32)
    CHECK(shellQuote("a b") == "\"a b\"");
    CHECK(commandLine("aseprite", {"-b", "x y"}) == "\"\"aseprite\" \"-b\" \"x y\"\"");
#else
    CHECK(shellQuote("it's") == "'it'\\''s'");
    CHECK(commandLine("aseprite", {"-b", "x y"}, "out.txt") == "'aseprite' '-b' 'x y' > 'out.txt'");
#endif

    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "cook_find";
    std::filesystem::remove_all(dir);
    const auto touch = [](const std::filesystem::path& p) {
        obskur::assets::writeFile(std::vector<std::uint8_t>{1}, p);
    };
    touch(dir / "b.aseprite");
    touch(dir / "sub" / "a.ase");
    touch(dir / "sub" / "a.png");
    const auto files = findAsepriteFiles(dir);
    REQUIRE(files.size() == 2);
    CHECK(files[0].filename() == "b.aseprite");
    CHECK(files[1].filename() == "a.ase");
    CHECK(findAsepriteFiles(dir / "b.aseprite").size() == 1);

    // The committed fixture source exists for the manual byte-for-byte check.
    CHECK(std::filesystem::exists(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures" /
                                  "aseprite" / "hero.aseprite"));
}

#if !defined(_WIN32)
// The whole cook through a stand-in for the Aseprite CLI: a shell script that answers the layer
// listing and "exports" by copying the committed fixture files. It checks the plumbing (working
// folder, redirection, which files are written and compared), not Aseprite itself.
TEST_CASE("cook aseprite: check mode compares fresh exports with the committed files") {
    const auto fixtures =
        std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures" / "aseprite";
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "cook_check";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "art");
    for (const char* f :
         {"hero.aseprite", "hero.png", "hero.json", "hero@normal.png", "hero@depth.png"}) {
        std::filesystem::copy_file(fixtures / f, dir / "art" / f);
    }
    const auto fake = dir / "fake_aseprite.sh";
    const std::string script =
        "#!/bin/sh\n"
        "for a in \"$@\"; do\n"
        "  if [ \"$prev\" = --sheet ]; then sheet=$a; fi\n"
        "  if [ \"$prev\" = --data ]; then data=$a; fi\n"
        "  prev=$a\n"
        "done\n"
        "if [ -z \"$sheet\" ]; then printf 'body\\n@normal\\n@depth\\n'; exit 0; fi\n"
        "cp '" +
        fixtures.string() +
        "'/\"$sheet\" \"$sheet\"\n"
        "if [ -n \"$data\" ]; then cp '" +
        fixtures.string() + "'/\"$data\" \"$data\"; fi\n";
    obskur::assets::writeFile({reinterpret_cast<const std::uint8_t*>(script.data()), script.size()},
                              fake);
    std::filesystem::permissions(fake, std::filesystem::perms::owner_all);

    const CookOptions check{.aseprite = fake.string(), .check = true};
    CHECK(cookAseprite(dir / "art" / "hero.aseprite", check));

    // A committed output that no longer matches fails the check; a real cook rewrites it.
    obskur::assets::writeFile(std::vector<std::uint8_t>{0}, dir / "art" / "hero@depth.png");
    CHECK_FALSE(cookAseprite(dir / "art" / "hero.aseprite", check));
    CHECK(cookAseprite(dir / "art" / "hero.aseprite", {.aseprite = fake.string()}));
    CHECK(cookAseprite(dir / "art" / "hero.aseprite", check));

    const auto blocked = dir / "art" / "hero@depth.png";
    std::filesystem::remove(blocked);
    std::filesystem::create_directory(blocked);
    CHECK_FALSE(cookAseprite(dir / "art" / "hero.aseprite", check));

    // A missing executable fails cleanly.
    CHECK_FALSE(cookAseprite(dir / "art" / "hero.aseprite",
                             {.aseprite = (dir / "no_such_aseprite").string()}));
}
#endif
