// devart through the renderer (roadmap M1.6): the generated tile set and every frame of the
// 4-direction character, packed into the atlas and drawn by the quad batcher, reproduce their
// texels exactly.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/atlas.hpp"
#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

namespace devart = obskur::devart;
using obskur::assets::Image;
using obskur::render::AtlasRegion;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kDuskViolet8{28, 23, 41, 255};

AtlasRegion sub(const AtlasRegion& sheet, glm::ivec2 pos, glm::ivec2 size) {
    AtlasRegion r = sheet;
    r.pos += pos;
    r.size = r.capacity = size;
    return r;
}

} // namespace

TEST_CASE("golden: devart tiles and character frames drawn exactly") {
    auto engine = obskur::test::makeRenderEngine(kDuskViolet);
    const devart::Output art = devart::generate(devart::kDefaultSeed);
    const auto regions = engine->atlas().add(std::vector<Image>{art.tiles, art.character});
    REQUIRE(regions[0].has_value());
    REQUIRE(regions[1].has_value());

    Image expected(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kDuskViolet8);
    const auto draw = [&](glm::ivec2 pos, const AtlasRegion& region, const Image& sheet,
                          glm::ivec2 src) {
        engine->debugSprites().push_back({.pos = pos, .region = region});
        for (int y = 0; y < region.size.y; ++y) {
            for (int x = 0; x < region.size.x; ++x) {
                const glm::u8vec4 t = sheet.at(src.x + x, src.y + y);
                if (obskur::assets::isOpaque(t)) expected.set(pos.x + x, pos.y + y, t);
            }
        }
    };

    // A ground strip of every tile, repeated, then the character's 16 frames standing on it.
    const glm::ivec2 tile{devart::kTileSize, devart::kTileSize};
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 20; ++x) {
            const auto& t = art.tileList[static_cast<std::size_t>((x + y * 5) % 12)];
            draw({x * tile.x, 100 + y * tile.y}, sub(*regions[0], t.pos, tile), art.tiles, t.pos);
        }
    }
    const glm::ivec2 f = devart::kCharacterFrame;
    for (int dir = 0; dir < 4; ++dir) {
        for (int frame = 0; frame < devart::kCharacterFrames; ++frame) {
            const glm::ivec2 src{frame * f.x, dir * f.y};
            const glm::ivec2 pos{8 + (dir * devart::kCharacterFrames + frame) * 19, 100 + 8 - f.y};
            draw(pos, sub(*regions[1], src, f), art.character, src);
        }
    }

    REQUIRE(engine->step(1));
    const Image& target = engine->lastTarget();
    const auto diff = obskur::test::compareImages(target, expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, target, expected, 0));
    CHECK(engine->renderStats().drawCalls == 1);

    const auto result =
        obskur::test::checkGolden("devart", target, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}
