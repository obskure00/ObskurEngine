#include "tools/devart/devart.hpp"

#include "core/log.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <string>

namespace obskur::devart {
namespace {

using assets::Image;

// The palette: dusky, low-saturation ramps for the M1 test scenes.
enum Colour : std::uint8_t {
    Ink,
    Dusk0,
    Dusk1,
    Grass0,
    Grass1,
    Grass2,
    Grass3,
    Grass4,
    Dirt0,
    Dirt1,
    Dirt2,
    Dirt3,
    Stone0,
    Stone1,
    Stone2,
    Stone3,
    Water0,
    Water1,
    Water2,
    Water3,
    Skin0,
    Skin1,
    Red0,
    Red1,
    Blue0,
    Blue1,
    Yellow,
    Bone,
    Hair0,
    Hair1,
    Hair2,
    kColourCount
};

// Dusk-toned (audit finding 5, roadmap M4.7): the terrain ramps sit low in value, about 72 %
// of the first palette's brightness pulled 12 % toward dusk violet, so lights and emissives
// (M5) have room above them, as in the reference picture (§1.2); skin and cloth keep a little
// more (85 %).
constexpr std::array<glm::u8vec4, kColourCount> kPalette{{
    {0x1a, 0x14, 0x23, 255}, {0x2b, 0x22, 0x40, 255}, {0x3f, 0x31, 0x57, 255}, // ink, dusk
    {0x1d, 0x2d, 0x23, 255}, {0x25, 0x3e, 0x27, 255}, {0x34, 0x51, 0x2d, 255},
    {0x49, 0x68, 0x34, 255}, {0x68, 0x80, 0x41, 255}, // grass
    {0x34, 0x25, 0x20, 255}, {0x49, 0x33, 0x27, 255}, {0x60, 0x47, 0x33, 255},
    {0x77, 0x5f, 0x46, 255}, // dirt
    {0x2b, 0x2c, 0x37, 255}, {0x3e, 0x40, 0x4b, 255}, {0x54, 0x56, 0x64, 255},
    {0x6e, 0x70, 0x7a, 255}, // stone
    {0x19, 0x29, 0x42, 255}, {0x21, 0x3d, 0x5c, 255}, {0x35, 0x58, 0x77, 255},
    {0x5a, 0x79, 0x8f, 255}, // water
    {0xb9, 0x9a, 0x7f, 255}, {0x9b, 0x70, 0x57, 255}, // skin
    {0x83, 0x34, 0x33, 255}, {0xa1, 0x4f, 0x3f, 255}, // red cloth
    {0x2c, 0x3d, 0x6f, 255}, {0x42, 0x58, 0x91, 255}, // blue cloth
    {0xb3, 0x97, 0x3d, 255}, {0xb7, 0xb3, 0xaf, 255}, // flower yellow, bone white
    {0x31, 0x21, 0x1d, 255}, {0x60, 0x3b, 0x23, 255}, {0x9c, 0x77, 0x40, 255}, // hair
}};

// PCG32 (O'Neill): small, fast and the same on every platform.
class Rng {
public:
    explicit Rng(std::uint64_t seed, std::uint64_t stream) : inc_(stream << 1u | 1u) {
        next();
        state_ += seed;
        next();
    }
    std::uint32_t next() {
        const std::uint64_t old = state_;
        state_ = old * 6364136223846793005ULL + inc_;
        const auto xorshifted = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
        const auto rot = static_cast<std::uint32_t>(old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
    }
    // Uniform in [0, n), n > 0 (Lemire's rejection would be overkill for art).
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }

private:
    std::uint64_t state_ = 0;
    std::uint64_t inc_;
};

glm::u8vec4 col(Colour c) {
    return kPalette[c];
}

void fill(Image& img, glm::ivec2 pos, glm::ivec2 size, Colour c) {
    for (int y = pos.y; y < pos.y + size.y; ++y) {
        for (int x = pos.x; x < pos.x + size.x; ++x) {
            if (x >= 0 && y >= 0 && x < img.width && y < img.height) img.set(x, y, col(c));
        }
    }
}

// Picks one of the shades by weight (percentages summing to 100).
Colour weighted(Rng& rng, std::span<const Colour> shades, std::span<const int> weights) {
    int r = rng.below(100);
    for (std::size_t i = 0; i < shades.size(); ++i) {
        if (r < weights[i]) return shades[i];
        r -= weights[i];
    }
    return shades.back();
}

// ---------------------------------------------------------------------------------------------
// Tiles

void noiseTile(Image& sheet, glm::ivec2 at, Rng& rng, std::span<const Colour> shades,
               std::span<const int> weights) {
    for (int y = 0; y < kTileSize; ++y) {
        for (int x = 0; x < kTileSize; ++x) {
            sheet.set(at.x + x, at.y + y, col(weighted(rng, shades, weights)));
        }
    }
}

void grassTile(Image& sheet, glm::ivec2 at, Rng& rng, int variant) {
    static constexpr Colour kShades[] = {Grass1, Grass2, Grass3};
    static constexpr int kWeights[] = {25, 55, 20};
    noiseTile(sheet, at, rng, kShades, kWeights);
    // Blades: short vertical strokes, light tip over a dark base.
    const int blades = 5 + variant * 2;
    for (int i = 0; i < blades; ++i) {
        const int x = rng.below(kTileSize);
        const int y = 2 + rng.below(kTileSize - 3);
        sheet.set(at.x + x, at.y + y, col(Grass0));
        sheet.set(at.x + x, at.y + y - 1, col(Grass4));
    }
}

void flowerTile(Image& sheet, glm::ivec2 at, Rng& rng, Colour petal) {
    grassTile(sheet, at, rng, 0);
    for (int i = 0; i < 4; ++i) {
        const int x = 1 + rng.below(kTileSize - 2);
        const int y = 1 + rng.below(kTileSize - 2);
        sheet.set(at.x + x - 1, at.y + y, col(petal));
        sheet.set(at.x + x + 1, at.y + y, col(petal));
        sheet.set(at.x + x, at.y + y - 1, col(petal));
        sheet.set(at.x + x, at.y + y + 1, col(petal));
        sheet.set(at.x + x, at.y + y, col(Yellow));
    }
}

void dirtTile(Image& sheet, glm::ivec2 at, Rng& rng) {
    static constexpr Colour kShades[] = {Dirt0, Dirt1, Dirt2, Dirt3};
    static constexpr int kWeights[] = {8, 40, 44, 8};
    noiseTile(sheet, at, rng, kShades, kWeights);
    for (int i = 0; i < 3; ++i) { // pebbles
        const int x = rng.below(kTileSize - 1);
        const int y = rng.below(kTileSize - 1);
        sheet.set(at.x + x, at.y + y, col(Stone2));
        sheet.set(at.x + x + 1, at.y + y + 1, col(Dirt0));
    }
}

void cobbleTile(Image& sheet, glm::ivec2 at, Rng& rng) {
    fill(sheet, at, {kTileSize, kTileSize}, Stone0); // mortar
    // Two rows of three stones, the second row offset by half a stone; wraps across the tile.
    for (int row = 0; row < 2; ++row) {
        for (int i = 0; i < 3; ++i) {
            const int sx = i * 6 + row * 3;
            const int sy = row * 8;
            const Colour face = rng.below(3) == 0 ? Stone1 : Stone2;
            for (int y = 1; y < 7; ++y) {
                for (int x = 1; x < 5; ++x) {
                    const int px = (sx + x) % kTileSize;
                    const Colour c = y == 1 ? Stone3 : (y == 6 || x == 4 ? Stone1 : face);
                    sheet.set(at.x + px, at.y + sy + y, col(c));
                }
            }
        }
    }
}

void waterTile(Image& sheet, glm::ivec2 at, Rng& rng, int phase) {
    fill(sheet, at, {kTileSize, kTileSize}, Water1);
    for (int y = 0; y < kTileSize; ++y) {
        if ((y + phase) % 4 != 0) continue;
        // A wavelet: a light run with a darker trough under it, at a random offset.
        const int start = rng.below(kTileSize);
        const int len = 3 + rng.below(4);
        for (int i = 0; i < len; ++i) {
            const int x = (start + i) % kTileSize;
            sheet.set(at.x + x, at.y + y, col(i == 0 || i == len - 1 ? Water2 : Water3));
            if (y + 1 < kTileSize) sheet.set(at.x + x, at.y + y + 1, col(Water0));
        }
    }
}

void generateTiles(Output& out, Rng& rng) {
    constexpr int kColumns = 4;
    const std::array<std::string, 12> names{"grass_0",   "grass_1",   "grass_2", "grass_3",
                                            "flowers_0", "flowers_1", "dirt_0",  "dirt_1",
                                            "stone_0",   "stone_1",   "water_0", "water_1"};
    out.tiles = Image(kColumns * kTileSize, 3 * kTileSize);
    for (std::size_t i = 0; i < names.size(); ++i) {
        const glm::ivec2 at{static_cast<int>(i % kColumns) * kTileSize,
                            static_cast<int>(i / kColumns) * kTileSize};
        out.tileList.push_back({.name = names[i], .pos = at});
        switch (i) {
        case 0:
        case 1:
        case 2:
        case 3:
            grassTile(out.tiles, at, rng, static_cast<int>(i));
            break;
        case 4:
            flowerTile(out.tiles, at, rng, Bone);
            break;
        case 5:
            flowerTile(out.tiles, at, rng, Red1);
            break;
        case 6:
        case 7:
            dirtTile(out.tiles, at, rng);
            break;
        case 8:
        case 9:
            cobbleTile(out.tiles, at, rng);
            break;
        default:
            waterTile(out.tiles, at, rng, static_cast<int>(i) - 10);
            break;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Isometric terrain (M2.4)
//
// Every mask is integer maths on texel centres scaled by 4 or 8, so no centre lies on an edge
// and neighbouring tiles partition the screen exactly when the engine places them (§10.2).

constexpr int kT = kTileSize;
constexpr int kL = kLevelHeight;

// A diamond top (2T × T): world offsets u (along x) and v (along y) from the cell's north
// corner, times 4.
bool inDiamond(int x, int y, int& u4, int& v4) {
    u4 = 4 * y + 2 * x - 2 * kT + 3;
    v4 = 4 * y - 2 * x + 2 * kT + 1;
    return u4 >= 0 && u4 < 4 * kT && v4 >= 0 && v4 < 4 * kT;
}

// A face row (T × (T/2 + L)): `along` is the distance along the face from its left end on
// screen, times 4, and depth how far below the row's top edge, times 4. South faces run
// down-right, east faces down-left.
bool inFace(int x, int y, bool east, int& along4, int& depth4) {
    along4 = 4 * x + 2;
    depth4 = east ? 4 * y + 2 * x - 2 * kT + 3 : 4 * y - 2 * x + 1;
    return depth4 >= 0 && depth4 < 4 * kL;
}

void topTile(Image& sheet, glm::ivec2 at, Rng& rng, std::span<const Colour> shades,
             std::span<const int> weights, Colour rim) {
    for (int y = 0; y < kT; ++y) {
        for (int x = 0; x < 2 * kT; ++x) {
            int u4 = 0, v4 = 0;
            if (!inDiamond(x, y, u4, v4)) continue;
            // The north-west and north-east edges are drawn into the top (§10.2): a light rim.
            const bool edge = u4 < 4 || v4 < 4;
            sheet.set(at.x + x, at.y + y, col(edge ? rim : weighted(rng, shades, weights)));
        }
    }
}

// mark: 1 darkens the left end, 2 the right end (cliff edge tiles).
void cliffTile(Image& sheet, glm::ivec2 at, Rng& rng, bool east, int mark) {
    static constexpr Colour kSouth[] = {Dirt1, Dirt2, Dirt3};
    static constexpr Colour kEast[] = {Dirt0, Dirt1, Dirt2};
    static constexpr int kWeights[] = {30, 55, 15};
    for (int y = 0; y < kT / 2 + kL; ++y) {
        for (int x = 0; x < kT; ++x) {
            int along4 = 0, depth4 = 0;
            if (!inFace(x, y, east, along4, depth4)) continue;
            Colour c = weighted(rng, east ? kEast : kSouth, kWeights);
            if (depth4 < 4) c = east ? Grass1 : Grass2; // the turf lip under the top
            if (depth4 / 4 % 5 == 4) c = east ? Ink : Dirt0; // strata
            if (((mark & 1) && x < 1) || ((mark & 2) && x >= kT - 1)) c = Ink;
            sheet.set(at.x + x, at.y + y, col(c));
        }
    }
}

// The triangle under a sloped side: the face row below a surface that rises toward the left
// (risesLeft) or right end of the row by one level.
void rampSideTile(Image& sheet, glm::ivec2 at, Rng& rng, bool east, bool risesLeft) {
    static constexpr Colour kShades[] = {Dirt1, Dirt2};
    static constexpr int kWeights[] = {60, 40};
    for (int y = 0; y < kT / 2 + kL; ++y) {
        for (int x = 0; x < kT; ++x) {
            int along4 = 0, depth4 = 0;
            if (!inFace(x, y, east, along4, depth4)) continue;
            // The surface is `along` below the row's top at the left end when it rises right.
            const int drop4 = risesLeft ? along4 : 4 * kT - along4;
            if (depth4 < drop4 * kL / kT) continue;
            const Colour c =
                depth4 < drop4 * kL / kT + 4 ? Grass1 : weighted(rng, kShades, kWeights);
            sheet.set(at.x + x, at.y + y, col(east ? static_cast<Colour>(c - 1) : c));
        }
    }
}

// A ramp or stairs rising north (west = false) or west, 2T × (T + L): u, v from the north
// corner, times 8.
void slopeTile(Image& sheet, glm::ivec2 at, Rng& rng, bool west, bool stairs) {
    static constexpr Colour kPath[] = {Dirt2, Dirt3};
    static constexpr int kWeights[] = {70, 30};
    for (int y = 0; y < kT + kL; ++y) {
        for (int x = 0; x < 2 * kT; ++x) {
            const int u8 = west ? 4 * y + 2 * x - 2 * kT + 3 : 4 * y + 6 * x - 6 * kT + 5;
            const int v8 = west ? 4 * y - 6 * x + 6 * kT - 1 : 4 * y - 2 * x + 2 * kT + 1;
            if (u8 < 0 || u8 >= 8 * kT || v8 < 0 || v8 >= 8 * kT) continue;
            // Distance up the slope, 0..T: v rising north, u rising west.
            const int up8 = west ? 8 * kT - u8 : 8 * kT - v8;
            Colour c = weighted(rng, kPath, kWeights);
            if (stairs) {
                const int step = up8 / (8 * kT / 4); // 4 steps
                const int into = up8 % (8 * kT / 4);
                c = into < 8 ? Stone1 : (step % 2 == 0 ? Stone2 : Stone3);
            }
            sheet.set(at.x + x, at.y + y, col(c));
        }
    }
}

void generateTerrain(Output& out, Rng& rng) {
    static constexpr Colour kGrass[] = {Grass1, Grass2, Grass3};
    static constexpr int kGrassWeights[] = {25, 55, 20};
    static constexpr Colour kDirt[] = {Dirt1, Dirt2, Dirt3};
    static constexpr int kDirtWeights[] = {40, 45, 15};
    static constexpr Colour kStone[] = {Stone1, Stone2, Stone3};
    static constexpr int kStoneWeights[] = {30, 50, 20};
    out.terrain = Image(8 * 2 * kT, kT + (kT / 2 + kL) + (kT + kL));
    const auto add = [&](std::string name, glm::ivec2 pos, glm::ivec2 size) {
        out.terrainList.push_back({.name = std::move(name), .pos = pos, .size = size});
        return pos;
    };
    // Row 0: diamond tops.
    const glm::ivec2 top{2 * kT, kT};
    for (int i = 0; i < 4; ++i) {
        topTile(out.terrain, add("top_grass_" + std::to_string(i), {i * top.x, 0}, top), rng,
                kGrass, kGrassWeights, Grass4);
    }
    for (int i = 0; i < 2; ++i) {
        topTile(out.terrain, add("top_dirt_" + std::to_string(i), {(4 + i) * top.x, 0}, top), rng,
                kDirt, kDirtWeights, Dirt3);
        topTile(out.terrain, add("top_stone_" + std::to_string(i), {(6 + i) * top.x, 0}, top), rng,
                kStone, kStoneWeights, Stone3);
    }
    // Row 1: face rows. Edge order: left, middle, right, single (world::CliffEdge).
    const glm::ivec2 face{kT, kT / 2 + kL};
    static constexpr const char* kEdges[] = {"left", "middle", "right", "single"};
    static constexpr int kMarks[] = {1, 0, 2, 3};
    for (int e = 0; e < 2; ++e) {
        for (int i = 0; i < 4; ++i) {
            const std::string name =
                std::string(e == 0 ? "cliff_south_" : "cliff_east_") + kEdges[i];
            cliffTile(out.terrain, add(name, {(e * 4 + i) * face.x, kT}, face), rng, e == 1,
                      kMarks[i]);
        }
    }
    // Ramp sides: south sides of ramps rising east and west, east sides rising north and south.
    // On screen a south face's left end is west; an east face's left end is south.
    rampSideTile(out.terrain, add("ramp_side_south_e", {8 * face.x, kT}, face), rng, false, false);
    rampSideTile(out.terrain, add("ramp_side_south_w", {9 * face.x, kT}, face), rng, false, true);
    rampSideTile(out.terrain, add("ramp_side_east_n", {10 * face.x, kT}, face), rng, true, false);
    rampSideTile(out.terrain, add("ramp_side_east_s", {11 * face.x, kT}, face), rng, true, true);
    // Row 2: slopes.
    const int row2 = kT + face.y;
    const glm::ivec2 slope{2 * kT, kT + kL};
    slopeTile(out.terrain, add("ramp_n", {0, row2}, slope), rng, false, false);
    slopeTile(out.terrain, add("ramp_w", {slope.x, row2}, slope), rng, true, false);
    slopeTile(out.terrain, add("stairs_n", {2 * slope.x, row2}, slope), rng, false, true);
}

// ---------------------------------------------------------------------------------------------
// Character

struct Look {
    Colour hair, shirt, shirtShade, trousers;
};

// One frame, facing down (dir 0), left (1) or up (3), with its top-left at `at`. Right (2) is
// left mirrored.
void drawFrame(Image& sheet, glm::ivec2 at, int dir, int frame, const Look& look) {
    Image f(kCharacterFrame.x, kCharacterFrame.y);
    const bool side = dir == 1;
    const bool passing = frame % 2 == 1; // frames 1 and 3: legs together, body up
    const int bob = passing ? -1 : 0;
    const int stride = frame == 0 ? 1 : (frame == 2 ? -1 : 0); // which leg leads

    // Legs (rows 18–22).
    if (side) {
        fill(f, {6 + stride, 18}, {2, 5}, look.trousers);
        fill(f, {8 - stride, 18}, {2, 5}, Dusk0); // the far leg, in shadow
        fill(f, {6 + stride, 22}, {3, 1}, Ink);
    } else {
        fill(f, {5, 18 - std::max(stride, 0)}, {2, 5}, look.trousers);
        fill(f, {9, 18 + std::min(stride, 0)}, {2, 5}, look.trousers);
        fill(f, {5, 22}, {2, 1}, Ink);
        fill(f, {9, 22}, {2, 1}, Ink);
    }
    // Body (rows 11–17) and arms that swing against the legs.
    const int bodyX = side ? 5 : 4;
    const int bodyW = side ? 6 : 8;
    fill(f, {bodyX, 11 + bob}, {bodyW, 7}, look.shirt);
    fill(f, {bodyX, 16 + bob}, {bodyW, 1}, look.shirtShade);
    if (side) {
        fill(f, {7 + stride, 12 + bob}, {2, 4}, look.shirtShade);
        f.set(7 + stride, 16 + bob, col(Skin0));
    } else {
        fill(f, {3, 12 + bob + std::max(stride, 0)}, {1, 4}, look.shirtShade);
        fill(f, {12, 12 + bob - std::min(stride, 0)}, {1, 4}, look.shirtShade);
        f.set(3, 16 + bob + std::max(stride, 0), col(Skin0));
        f.set(12, 16 + bob - std::min(stride, 0), col(Skin0));
    }
    // Head (rows 3–10) with hair; the face shows from the front and the side.
    const int headX = side ? 5 : 4;
    const int headW = side ? 7 : 8;
    fill(f, {headX, 3 + bob}, {headW, 8}, Skin0);
    fill(f, {headX, 10 + bob}, {headW, 1}, Skin1);
    if (dir == 3) { // back of the head
        fill(f, {headX, 2 + bob}, {headW, 8}, look.hair);
    } else {
        fill(f, {headX, 2 + bob}, {headW, 3}, look.hair);
        if (side) { // facing left: the hair falls down the back (right) of the head
            fill(f, {headX + headW - 3, 2 + bob}, {3, 6}, look.hair);
            f.set(headX + 1, 7 + bob, col(Ink));
        } else {
            f.set(headX, 5 + bob, col(look.hair));
            f.set(headX + headW - 1, 5 + bob, col(look.hair));
            f.set(6, 7 + bob, col(Ink));
            f.set(9, 7 + bob, col(Ink));
        }
    }
    // Outline: every transparent texel next to an opaque one becomes ink.
    Image outlined = f;
    for (int y = 0; y < f.height; ++y) {
        for (int x = 0; x < f.width; ++x) {
            if (f.at(x, y).a != 0) continue;
            const glm::ivec2 n[] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
            for (const glm::ivec2 p : n) {
                if (p.x >= 0 && p.y >= 0 && p.x < f.width && p.y < f.height && f.at(p.x, p.y).a) {
                    outlined.set(x, y, col(Ink));
                    break;
                }
            }
        }
    }
    for (int y = 0; y < f.height; ++y) {
        for (int x = 0; x < f.width; ++x) sheet.set(at.x + x, at.y + y, outlined.at(x, y));
    }
}

void generateCharacter(Output& out, Rng& rng) {
    static constexpr Colour kHair[] = {Hair0, Hair1, Hair2, Ink};
    static constexpr Colour kShirts[][2] = {{Red1, Red0}, {Blue1, Blue0}, {Grass3, Grass1}};
    const auto shirt = static_cast<std::size_t>(rng.below(3));
    const Look look{.hair = kHair[rng.below(4)],
                    .shirt = kShirts[shirt][0],
                    .shirtShade = kShirts[shirt][1],
                    .trousers = rng.below(2) == 0 ? Dusk1 : Dirt1};

    out.character = Image(kCharacterFrames * kCharacterFrame.x, 4 * kCharacterFrame.y);
    for (int dir = 0; dir < 4; ++dir) {
        for (int frame = 0; frame < kCharacterFrames; ++frame) {
            const glm::ivec2 at{frame * kCharacterFrame.x, dir * kCharacterFrame.y};
            if (dir == 2) { // right: the left row mirrored
                for (int y = 0; y < kCharacterFrame.y; ++y) {
                    for (int x = 0; x < kCharacterFrame.x; ++x) {
                        out.character.set(at.x + x, at.y + y,
                                          out.character.at(at.x + kCharacterFrame.x - 1 - x,
                                                           kCharacterFrame.y + y));
                    }
                }
            } else {
                drawFrame(out.character, at, dir, frame, look);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Files

std::vector<std::uint8_t> bytesOf(const std::string& text) {
    return {text.begin(), text.end()};
}

std::string hex2(unsigned v) {
    static constexpr char kDigits[] = "0123456789abcdef";
    return {kDigits[(v >> 4) & 0xF], kDigits[v & 0xF]};
}

// ---------------------------------------------------------------------------------------------
// Analytic normal maps (M5.2): tangent-space normals (x screen right, y screen up, z toward the
// viewer) encoded 128 + 127·n, opaque where the albedo is. Integer maths only.

int isqrt(int v) {
    int r = 0;
    while ((r + 1) * (r + 1) <= v) ++r;
    return r;
}

glm::u8vec4 normalTexel(int nx, int ny) {
    // At most 100 sideways, so the normal keeps facing the viewer (z ≥ 78).
    const int len = isqrt(nx * nx + ny * ny);
    if (len > 100) {
        nx = nx * 100 / len;
        ny = ny * 100 / len;
    }
    const int nz = isqrt(127 * 127 - nx * nx - ny * ny);
    return {static_cast<std::uint8_t>(128 + nx), static_cast<std::uint8_t>(128 + ny),
            static_cast<std::uint8_t>(128 + nz), 255};
}

int luma(glm::u8vec4 c) {
    return (2 * c.r + 5 * c.g + c.b) / 8;
}

// Bumps from the albedo: brighter texels read as raised (painted highlights stand out), within
// each opaque region; transparent neighbours count as the texel itself.
Image bumpNormals(const Image& albedo) {
    Image out(albedo.width, albedo.height);
    const auto h = [&](int x, int y, int fallback) {
        if (x < 0 || y < 0 || x >= albedo.width || y >= albedo.height) return fallback;
        const glm::u8vec4 c = albedo.at(x, y);
        return c.a == 0 ? fallback : luma(c);
    };
    for (int y = 0; y < albedo.height; ++y) {
        for (int x = 0; x < albedo.width; ++x) {
            const glm::u8vec4 c = albedo.at(x, y);
            if (c.a == 0) continue;
            const int self = luma(c);
            const int dx = h(x + 1, y, self) - h(x - 1, y, self);
            const int dy = h(x, y + 1, self) - h(x, y - 1, self);
            // Height rises with luma; screen y runs down, tangent y up.
            out.set(x, y, normalTexel(-dx, dy));
        }
    }
    return out;
}

// The character's frames as rounded bodies: across each row's opaque span the normal turns from
// facing left to facing right, and the top rows of the head tilt up.
Image characterNormals(const Image& sheet) {
    Image out(sheet.width, sheet.height);
    for (int fy = 0; fy < sheet.height; fy += kCharacterFrame.y) {
        for (int fx = 0; fx < sheet.width; fx += kCharacterFrame.x) {
            int top = kCharacterFrame.y;
            for (int y = 0; y < kCharacterFrame.y && top == kCharacterFrame.y; ++y) {
                for (int x = 0; x < kCharacterFrame.x; ++x) {
                    if (sheet.at(fx + x, fy + y).a != 0) {
                        top = y;
                        break;
                    }
                }
            }
            for (int y = 0; y < kCharacterFrame.y; ++y) {
                int left = -1, right = -1;
                for (int x = 0; x < kCharacterFrame.x; ++x) {
                    if (sheet.at(fx + x, fy + y).a == 0) continue;
                    if (left < 0) left = x;
                    right = x;
                }
                if (left < 0) continue;
                const int span = right - left + 1;
                const int up = y - top < 3 ? 60 - 20 * (y - top) : 0;
                for (int x = left; x <= right; ++x) {
                    if (sheet.at(fx + x, fy + y).a == 0) continue;
                    const int across = 2 * (x - left) + 1 - span; // −span+1 .. span−1
                    out.set(fx + x, fy + y, normalTexel(across * 80 / span, up));
                }
            }
        }
    }
    return out;
}

} // namespace

std::span<const glm::u8vec4> palette() {
    return kPalette;
}

Output generate(std::uint32_t seed) {
    Output out;
    out.seed = seed;
    // Separate streams, so changing one generator never shifts the other's output.
    Rng tiles(seed, 1);
    Rng character(seed, 2);
    Rng terrain(seed, 3);
    generateTiles(out, tiles);
    generateCharacter(out, character);
    generateTerrain(out, terrain);
    out.tilesNormal = bumpNormals(out.tiles);
    out.characterNormal = characterNormals(out.character);
    out.terrainNormal = bumpNormals(out.terrain);
    return out;
}

const TerrainTile* findTerrainTile(const Output& output, std::string_view name) {
    for (const TerrainTile& t : output.terrainList) {
        if (t.name == name) return &t;
    }
    return nullptr;
}

std::vector<File> encode(const Output& output) {
    std::vector<File> files;
    const auto png = [&](const char* name, const Image& image) {
        auto bytes = assets::encodePng(image);
        files.push_back(
            {.name = name, .bytes = bytes ? std::move(*bytes) : std::vector<std::uint8_t>{}});
    };
    const std::string seed = std::to_string(output.seed);

    png("tiles.png", output.tiles);
    png("tiles@normal.png", output.tilesNormal);
    std::string tiles = "{\n  \"generator\": \"obskur_devart\",\n  \"seed\": " + seed +
                        ",\n  \"image\": \"tiles.png\",\n  \"tileSize\": [" +
                        std::to_string(kTileSize) + ", " + std::to_string(kTileSize) +
                        "],\n  \"tiles\": [\n";
    for (std::size_t i = 0; i < output.tileList.size(); ++i) {
        const Tile& t = output.tileList[i];
        tiles += "    {\"name\": \"" + t.name + "\", \"x\": " + std::to_string(t.pos.x) +
                 ", \"y\": " + std::to_string(t.pos.y) + "}" +
                 (i + 1 < output.tileList.size() ? ",\n" : "\n");
    }
    tiles += "  ]\n}\n";
    files.push_back({.name = "tiles.json", .bytes = bytesOf(tiles)});

    png("character.png", output.character);
    png("character@normal.png", output.characterNormal);
    std::string character =
        "{\n  \"generator\": \"obskur_devart\",\n  \"seed\": " + seed +
        ",\n  \"image\": \"character.png\",\n  \"frameSize\": [" +
        std::to_string(kCharacterFrame.x) + ", " + std::to_string(kCharacterFrame.y) +
        "],\n  \"pivot\": [" + std::to_string(kCharacterFrame.x / 2) + ", " +
        std::to_string(kCharacterFrame.y - 1) +
        "],\n  \"frames\": " + std::to_string(kCharacterFrames) +
        ",\n  \"frameMs\": " + std::to_string(kCharacterFrameMs) + ",\n  \"directions\": [";
    for (std::size_t i = 0; i < std::size(kDirections); ++i) {
        character += "\"" + std::string(kDirections[i]) + "\"" +
                     (i + 1 < std::size(kDirections) ? ", " : "");
    }
    character += "]\n}\n";
    files.push_back({.name = "character.json", .bytes = bytesOf(character)});

    png("terrain.png", output.terrain);
    png("terrain@normal.png", output.terrainNormal);
    std::string terrain = "{\n  \"generator\": \"obskur_devart\",\n  \"seed\": " + seed +
                          ",\n  \"image\": \"terrain.png\",\n  \"projection\": \"isometric 2:1\"" +
                          ",\n  \"tileSize\": " + std::to_string(kTileSize) +
                          ",\n  \"levelHeight\": " + std::to_string(kLevelHeight) +
                          ",\n  \"tiles\": [\n";
    for (std::size_t i = 0; i < output.terrainList.size(); ++i) {
        const TerrainTile& t = output.terrainList[i];
        terrain += "    {\"name\": \"" + t.name + "\", \"x\": " + std::to_string(t.pos.x) +
                   ", \"y\": " + std::to_string(t.pos.y) + ", \"w\": " + std::to_string(t.size.x) +
                   ", \"h\": " + std::to_string(t.size.y) + "}" +
                   (i + 1 < output.terrainList.size() ? ",\n" : "\n");
    }
    terrain += "  ]\n}\n";
    files.push_back({.name = "terrain.json", .bytes = bytesOf(terrain)});

    std::string hex;
    for (const glm::u8vec4 c : kPalette) hex += hex2(c.r) + hex2(c.g) + hex2(c.b) + "\n";
    files.push_back({.name = "palette.hex", .bytes = bytesOf(hex)});
    return files;
}

bool write(std::span<const File> files, const std::filesystem::path& dir) {
    for (const File& f : files) {
        if (f.bytes.empty() || !assets::writeFile(f.bytes, dir / f.name)) return false;
    }
    return true;
}

std::vector<std::string> compare(std::span<const File> files, const std::filesystem::path& dir) {
    std::vector<std::string> differing;
    for (const File& f : files) {
        std::ifstream in(dir / f.name, std::ios::binary);
        if (!in) {
            differing.push_back(f.name);
            continue;
        }
        const std::vector<std::uint8_t> have{std::istreambuf_iterator<char>(in),
                                             std::istreambuf_iterator<char>()};
        if (have != f.bytes) differing.push_back(f.name);
    }
    return differing;
}

} // namespace obskur::devart
