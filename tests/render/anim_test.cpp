// Sprite animation (roadmap M4.2, ARCHITECTURE.md §11): heroes animated from the Aseprite
// fixture show the frame their clip reaches after n fixed steps, mirrored where a direction comes
// from a mirror rule. The frame matches a CPU composite of the expected sheet frames and the
// committed golden.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/quad.hpp"
#include "sim/anim/animator.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>

namespace {

using obskur::anim::Direction;
using obskur::assets::Image;

constexpr glm::vec4 kClear{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kClear8{28, 23, 41, 255};

struct Hero {
    glm::vec3 foot;
    const char* clip;
    Direction dir;
    int expectedFrame; // the sheet frame after kSteps
    bool flipped;
};

// 40 steps = 666 680 µs. walk (4 × 120 ms): 186 680 µs into the second cycle, frame 1 of the
// clip. idle (12 13 14 13 at 200, 200, 260, 200 ms): past 660 000, the second 13. attack (80,
// 80, 160 ms, once): done, holding 17.
constexpr int kSteps = 40;
constexpr Hero kHeroes[] = {
    {{60.0f, 40.0f, 0.0f}, "walk", Direction::S, 1, false},
    {{100.0f, 20.0f, 0.0f}, "walk", Direction::W, 5, true},
    {{140.0f, 0.0f, 0.0f}, "idle", Direction::S, 13, false},
    {{200.0f, -20.0f, 0.0f}, "attack", Direction::E, 17, false},
    {{240.0f, -40.0f, 0.0f},
     "walk",
     Direction::NW,
     5,
     true}, // north-west: its west part, east mirrored
};

} // namespace

TEST_CASE("golden: animated sprites show the right frame after n steps") {
    auto engine = obskur::test::makeRenderEngine(kClear);
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                         "fixtures" / "aseprite"));
    const auto sheet = engine->assets().loadNow<obskur::anim::SpriteSheet>("hero.json");
    REQUIRE(sheet.ready());

    auto& scene = engine->scene();
    for (const Hero& h : kHeroes) {
        const auto e = scene.spawn(h.foot);
        scene.registry().emplace<obskur::scene::Sprite>(e);
        auto& a = scene.registry().emplace<obskur::anim::Animator>(e);
        a.sheet = sheet.id();
        a.play(h.clip, h.dir);
    }
    REQUIRE(engine->step(kSteps));

    // The CPU reference: each expected sheet frame, mirrored when flipped, with its foot texel
    // (the pivot slice, mirrored too) on the snapped foot point.
    Image expected(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kClear8);
    for (const Hero& h : kHeroes) {
        const obskur::anim::Frame& f = sheet->frames[static_cast<std::size_t>(h.expectedFrame)];
        const glm::ivec2 pivot =
            h.flipped ? glm::ivec2(f.size.x - 1 - f.pivot.x, f.pivot.y) : f.pivot;
        const glm::ivec2 pos = obskur::render::billboardSpritePos(h.foot, pivot);
        for (int y = 0; y < f.size.y; ++y) {
            for (int x = 0; x < f.size.x; ++x) {
                const int sx = h.flipped ? f.size.x - 1 - x : x;
                const glm::u8vec4 t = sheet->albedo.at(f.pos.x + sx, f.pos.y + y);
                if (obskur::assets::isOpaque(t)) expected.set(pos.x + x, pos.y + y, t);
            }
        }
    }
    CHECK(engine->renderStats().quads == std::size(kHeroes));
    CHECK(engine->lastTarget() == expected);

    const auto golden = obskur::test::checkGolden("anim_hero", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
