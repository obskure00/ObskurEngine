#include "sim/assets/vfs.hpp"

#include "sim/assets/image.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using namespace obskur::assets;

namespace {

std::filesystem::path freshDir(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

void writeText(const std::filesystem::path& file, const std::string& text) {
    writeFile({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}, file);
}

} // namespace

TEST_CASE("Vfs paths: normalisation, parents and relative references") {
    CHECK(normalizePath("sprites/hero.png") == "sprites/hero.png");
    CHECK(normalizePath("sprites\\\\hero.png") == "sprites/hero.png");
    CHECK(normalizePath("./sprites//hero.png/") == "sprites/hero.png");
    CHECK_FALSE(normalizePath("").has_value());
    CHECK_FALSE(normalizePath("/etc/passwd").has_value());
    CHECK_FALSE(normalizePath("C:/x.png").has_value());
    CHECK_FALSE(normalizePath("a/../../b").has_value());
    CHECK_FALSE(normalizePath("./").has_value());

    CHECK(parentPath("maps/town/a.tmj") == "maps/town");
    CHECK(parentPath("a.tmj").empty());

    CHECK(resolveRelative("sprites/hero.json", "hero.png") == "sprites/hero.png");
    CHECK(resolveRelative("maps/town/a.tmj", "../../tilesets/t.tsj") == "tilesets/t.tsj");
    CHECK(resolveRelative("a.json", "b/c.png") == "b/c.png");
    CHECK_FALSE(resolveRelative("a.json", "../b.png").has_value());
    CHECK_FALSE(resolveRelative("a.json", "/abs.png").has_value());
}

TEST_CASE("Vfs: loose folders, later mounts override earlier ones, modification times") {
    const auto engine = freshDir("vfs_engine");
    const auto game = freshDir("vfs_game");
    writeText(engine / "palettes" / "dusk.hex", "engine");
    writeText(engine / "only_engine.txt", "e");
    writeText(game / "palettes" / "dusk.hex", "game");

    Vfs vfs;
    CHECK_FALSE(vfs.mount(engine / "missing"));
    REQUIRE(vfs.mount(engine));
    REQUIRE(vfs.mount(game));
    CHECK(vfs.mounts().size() == 2);

    CHECK(vfs.readText("palettes/dusk.hex") == "game");
    CHECK(vfs.readText("./palettes\\\\dusk.hex") == "game");
    CHECK(vfs.readText("only_engine.txt") == "e");
    CHECK(vfs.exists("only_engine.txt"));
    CHECK_FALSE(vfs.exists("missing.txt"));
    CHECK_FALSE(vfs.read("missing.txt").has_value());
    CHECK_FALSE(vfs.read("../vfs_game/palettes/dusk.hex").has_value()); // never leaves a mount
    CHECK_FALSE(vfs.exists("palettes")); // folders are not files

    const auto bytes = vfs.read("only_engine.txt");
    REQUIRE(bytes.has_value());
    CHECK(bytes->size() == 1);

    const auto before = vfs.modifiedTime("only_engine.txt");
    REQUIRE(before.has_value());
    CHECK_FALSE(vfs.modifiedTime("missing.txt").has_value());
    std::filesystem::last_write_time(engine / "only_engine.txt",
                                     std::filesystem::last_write_time(engine / "only_engine.txt") +
                                         std::chrono::seconds(5));
    CHECK(vfs.modifiedTime("only_engine.txt") != before);

    vfs.clearMounts();
    CHECK_FALSE(vfs.exists("only_engine.txt"));
}

TEST_CASE("VFS reads empty, exact block and multi-block binary files unchanged") {
    const auto root = freshDir("binary_blocks");
    Vfs vfs;
    REQUIRE(vfs.mount(root));
    for (const auto n : {0, 8192, 16387}) {
        std::string content(static_cast<std::size_t>(n), '\0');
        if (n > 0) {
            content[0] = static_cast<char>(0xff);
            content.back() = 'x';
        }
        writeText(root / "blob.bin", content);
        const auto bytes = vfs.read("blob.bin");
        REQUIRE(bytes);
        REQUIRE(bytes->size() == content.size());
        if (n > 0) {
            CHECK(bytes->front() == 255);
            CHECK(bytes->at(1) == 0);
            CHECK(bytes->back() == 'x');
        }
    }
}
