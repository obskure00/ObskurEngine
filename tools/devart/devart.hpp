#pragma once

// obskur_devart (ARCHITECTURE.md §13.3, roadmap M1.6): placeholder art generated from a curated
// palette, so the engine can be verified and its tests stay licence-free until real art arrives
// (M4). M1 generates a tile set and a 4-direction walking character, as PNG + JSON.
//
// Output depends only on the seed: integer maths and a fixed generator, no floating point and no
// <random> distributions, so every platform produces the same bytes (roadmap M1.6).

#include "sim/assets/image.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::devart {

inline constexpr std::uint32_t kDefaultSeed = 1;
inline constexpr int kTileSize = 16;
inline constexpr glm::ivec2 kCharacterFrame{16, 24};
inline constexpr int kCharacterFrames = 4;   // walk cycle: contact, pass, contact, pass
inline constexpr int kCharacterFrameMs = 150;
// Rows of the character sheet, top to bottom.
inline constexpr std::string_view kDirections[] = {"down", "left", "right", "up"};

// The curated palette, opaque RGBA. Every opaque texel devart draws is one of these.
std::span<const glm::u8vec4> palette();

struct Tile {
    std::string name;  // grass_0, dirt_1, ...
    glm::ivec2 pos{0, 0}; // top-left texel in the tile sheet
};

struct Output {
    std::uint32_t seed = kDefaultSeed;
    assets::Image tiles;       // kTileSize tiles in a grid
    std::vector<Tile> tileList;
    assets::Image character;   // kCharacterFrames columns × 4 direction rows of kCharacterFrame
};

// Generates everything for a seed.
Output generate(std::uint32_t seed = kDefaultSeed);

// The files devart writes, by name, as bytes: tiles.png, tiles.json, character.png,
// character.json and palette.hex. JSON and text use '\n' line ends on every platform.
struct File {
    std::string name;
    std::vector<std::uint8_t> bytes;
};
std::vector<File> encode(const Output& output);

// Writes the files into dir. Returns false and logs on failure.
bool write(std::span<const File> files, const std::filesystem::path& dir);

// Compares the files with the ones in dir. Returns the names that are missing or differ.
std::vector<std::string> compare(std::span<const File> files, const std::filesystem::path& dir);

} // namespace obskur::devart
