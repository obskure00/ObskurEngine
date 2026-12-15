// obskur_devart (roadmap M1.6, ARCHITECTURE.md §13.3): the placeholder art is reproducible (same
// seed, same bytes, on every platform), uses only the curated palette, and has the documented
// layout. The committed assets/devart is seed 1's output and must regenerate byte for byte.

#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

namespace devart = obskur::devart;
using obskur::assets::Image;

bool inPalette(glm::u8vec4 c) {
    const auto p = devart::palette();
    return std::find(p.begin(), p.end(), c) != p.end();
}

int offPalette(const Image& image) {
    int count = 0;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const glm::u8vec4 c = image.at(x, y);
            if (c.a != 0 && !inPalette(c)) ++count;
        }
    }
    return count;
}

std::string text(const devart::File& f) {
    return {f.bytes.begin(), f.bytes.end()};
}

} // namespace

TEST_CASE("devart: the same seed gives the same bytes") {
    const auto a = devart::encode(devart::generate(1));
    const auto b = devart::encode(devart::generate(1));
    REQUIRE(a.size() == 10);
    REQUIRE(b.size() == a.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].name == b[i].name);
        CHECK_FALSE(a[i].bytes.empty());
        CHECK_MESSAGE(a[i].bytes == b[i].bytes, a[i].name);
    }
}

TEST_CASE("devart: normal maps cover exactly the opaque texels with unit normals") {
    const devart::Output out = devart::generate(1);
    const std::pair<const obskur::assets::Image*, const obskur::assets::Image*> maps[] = {
        {&out.tiles, &out.tilesNormal},
        {&out.character, &out.characterNormal},
        {&out.terrain, &out.terrainNormal}};
    for (const auto& [albedo, normal] : maps) {
        REQUIRE(normal->width == albedo->width);
        REQUIRE(normal->height == albedo->height);
        for (int y = 0; y < albedo->height; ++y) {
            for (int x = 0; x < albedo->width; ++x) {
                const glm::u8vec4 n = normal->at(x, y);
                CHECK((n.a != 0) == (albedo->at(x, y).a != 0));
                if (n.a == 0) continue;
                const int nx = n.r - 128, ny = n.g - 128, nz = n.b - 128;
                const int len2 = nx * nx + ny * ny + nz * nz;
                CHECK(nz > 0); // toward the viewer
                CHECK(len2 <= 127 * 127);
                CHECK(len2 > 126 * 126 - 300);
            }
        }
    }
    // The character is rounded: the left edge of a frame leans left, the right edge right.
    const obskur::assets::Image& c = out.characterNormal;
    int left = 0, right = 0;
    for (int x = 0; x < devart::kCharacterFrame.x; ++x) {
        if (c.at(x, 14).a == 0) continue;
        if (left == 0) left = c.at(x, 14).r - 128;
        right = c.at(x, 14).r - 128;
    }
    CHECK(left < -40);
    CHECK(right > 40);
}

TEST_CASE("devart: a different seed gives different art") {
    const devart::Output one = devart::generate(1);
    const devart::Output two = devart::generate(2);
    CHECK(one.tiles != two.tiles);
    CHECK(one.tiles.width == two.tiles.width);
    CHECK(one.tiles.height == two.tiles.height);
    CHECK(one.character.width == two.character.width);
}

TEST_CASE("devart: every opaque texel comes from the curated palette") {
    for (const std::uint32_t seed : {1u, 2u, 3u, 12345u}) {
        const devart::Output out = devart::generate(seed);
        CHECK(offPalette(out.tiles) == 0);
        CHECK(offPalette(out.character) == 0);
        CHECK(offPalette(out.terrain) == 0);
    }
    // The palette is opaque and has no duplicates.
    const auto p = devart::palette();
    CHECK(p.size() >= 16);
    for (std::size_t i = 0; i < p.size(); ++i) {
        CHECK(p[i].a == 255);
        for (std::size_t j = i + 1; j < p.size(); ++j) CHECK(p[i] != p[j]);
    }
}

TEST_CASE("devart: tiles are opaque 16 px squares on a grid") {
    const devart::Output out = devart::generate(1);
    REQUIRE(out.tileList.size() == 12);
    CHECK(out.tiles.width % devart::kTileSize == 0);
    CHECK(out.tiles.height % devart::kTileSize == 0);
    for (const devart::Tile& t : out.tileList) {
        CHECK(t.pos.x % devart::kTileSize == 0);
        CHECK(t.pos.y % devart::kTileSize == 0);
        CHECK(t.pos.x + devart::kTileSize <= out.tiles.width);
        CHECK(t.pos.y + devart::kTileSize <= out.tiles.height);
    }
    for (std::size_t i = 0; i < out.tiles.pixels.size(); i += 4) {
        if (out.tiles.pixels[i + 3] != 255) {
            FAIL("tile texel " << i / 4 << " is not opaque");
            break;
        }
    }
}

TEST_CASE("devart: the character has 4 directions of 4 frames, right mirroring left") {
    const devart::Output out = devart::generate(1);
    const glm::ivec2 f = devart::kCharacterFrame;
    REQUIRE(out.character.width == devart::kCharacterFrames * f.x);
    REQUIRE(out.character.height == 4 * f.y);
    for (int dir = 0; dir < 4; ++dir) {
        for (int frame = 0; frame < devart::kCharacterFrames; ++frame) {
            int opaque = 0;
            bool edgeClear = true; // transparent side columns: neighbouring frames never touch
            for (int y = 0; y < f.y; ++y) {
                for (int x = 0; x < f.x; ++x) {
                    const glm::u8vec4 c = out.character.at(frame * f.x + x, dir * f.y + y);
                    if (c.a == 0) continue;
                    ++opaque;
                    if (x == 0 || x == f.x - 1) edgeClear = false;
                    // Right (row 2) is left (row 1) mirrored.
                    if (dir == 2) {
                        CHECK(c == out.character.at(frame * f.x + f.x - 1 - x, f.y + y));
                    }
                }
            }
            CHECK(opaque > 100);
            CHECK(edgeClear);
        }
    }
    // The feet stand on the pivot row: the last row of a standing frame has opaque texels.
    int feet = 0;
    for (int x = 0; x < f.x; ++x) feet += out.character.at(x, f.y - 1).a != 0 ? 1 : 0;
    CHECK(feet > 0);
}

TEST_CASE("devart: isometric terrain tiles cover exactly their projected surface") {
    const devart::Output out = devart::generate(devart::kDefaultSeed);
    REQUIRE(out.terrain.width == 256);
    REQUIRE(out.terrain.height == 72);
    // Each surface's texel count equals its world area: the 2:1 projection keeps the area of
    // flat and upright surfaces, and doubles that of a slope rising one level per cell.
    const auto opaque = [&](const devart::TerrainTile& t) {
        int n = 0;
        for (int y = 0; y < t.size.y; ++y) {
            for (int x = 0; x < t.size.x; ++x) n += out.terrain.at(t.pos.x + x, t.pos.y + y).a != 0;
        }
        return n;
    };
    int tops = 0, faces = 0, sides = 0, slopes = 0;
    for (const devart::TerrainTile& t : out.terrainList) {
        const std::string& name = t.name;
        if (name.starts_with("top_")) {
            CHECK(t.size == glm::ivec2(32, 16));
            CHECK(opaque(t) == 16 * 16);
            ++tops;
        } else if (name.starts_with("cliff_")) {
            CHECK(t.size == glm::ivec2(16, 24));
            CHECK(opaque(t) == 16 * 16);
            ++faces;
        } else if (name.starts_with("ramp_side_")) {
            CHECK(t.size == glm::ivec2(16, 24));
            CHECK(opaque(t) == 16 * 16 / 2);
            ++sides;
        } else {
            CHECK(t.size == glm::ivec2(32, 32));
            CHECK(opaque(t) == 2 * 16 * 16);
            ++slopes;
        }
    }
    CHECK(tops == 8);
    CHECK(faces == 8);
    CHECK(sides == 4);
    CHECK(slopes == 3);
    REQUIRE(devart::findTerrainTile(out, "cliff_east_single") != nullptr);
    CHECK(devart::findTerrainTile(out, "cliff_east_single")->pos == glm::ivec2(112, 16));
    CHECK(devart::findTerrainTile(out, "nope") == nullptr);
}

TEST_CASE("devart: the JSON and palette files describe the images") {
    const auto files = devart::encode(devart::generate(7));
    const auto find = [&](const char* name) -> const devart::File& {
        for (const auto& f : files) {
            if (f.name == name) return f;
        }
        FAIL("missing " << name);
        return files.front();
    };
    const std::string tiles = text(find("tiles.json"));
    CHECK(tiles.find("\"seed\": 7") != std::string::npos);
    CHECK(tiles.find("\"tileSize\": [16, 16]") != std::string::npos);
    CHECK(tiles.find("\"name\": \"water_1\", \"x\": 48, \"y\": 32") != std::string::npos);
    const std::string character = text(find("character.json"));
    CHECK(character.find("\"frameSize\": [16, 24]") != std::string::npos);
    CHECK(character.find("\"pivot\": [8, 23]") != std::string::npos);
    CHECK(character.find("\"directions\": [\"down\", \"left\", \"right\", \"up\"]") !=
          std::string::npos);
    CHECK(tiles.find('\r') == std::string::npos);
    const std::string terrain = text(find("terrain.json"));
    CHECK(terrain.find("\"name\": \"ramp_n\", \"x\": 0, \"y\": 40, \"w\": 32, \"h\": 32") !=
          std::string::npos);
    const std::string hex = text(find("palette.hex"));
    CHECK(hex.size() == devart::palette().size() * 7); // "rrggbb\n" per colour
    CHECK(hex.substr(0, 7) == "1a1423\n");
}

TEST_CASE("devart: the committed assets/devart is seed 1's output, byte for byte") {
    // Regenerating on every CI platform proves the output does not depend on the compiler or the
    // C library. After an intended change, run `obskur_devart --out assets/devart` and commit.
    const std::filesystem::path dir = std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets/devart";
    const auto files = devart::encode(devart::generate(devart::kDefaultSeed));
    const auto differing = devart::compare(files, dir);
    std::string names;
    for (const auto& n : differing) names += n + " ";
    CHECK_MESSAGE(differing.empty(), "differ from seed 1: " << names);
}
