// Sprite layers and equipment (roadmap M12.5, ARCHITECTURE.md §15.4): a hero wearing armour and
// a sword in all four directions. The layer sheets share the hero sheet's layout, so the body's
// Animator drives them; they draw at the body's depth in slot order, and a palette swap gives a
// gold variant of the same armour sheet. The frame matches a CPU composite and the golden.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/quad.hpp"
#include "rpg/items/equipment.hpp"
#include "sim/anim/animator.hpp"
#include "sim/fx/palette.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using obskur::anim::Direction;
using obskur::assets::Image;

constexpr glm::vec4 kClear{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kClear8{28, 23, 41, 255};

struct Hero {
    glm::vec3 foot;
    Direction dir;
    int expectedFrame; // after kSteps of "walk" (see anim_test.cpp)
    bool flipped;
    bool gold; // the armour's palette swap
};

constexpr int kSteps = 40;
constexpr Hero kHeroes[] = {
    {{60.0f, 40.0f, 0.0f}, Direction::S, 1, false, false},
    {{100.0f, 20.0f, 0.0f}, Direction::W, 5, true, false},
    {{140.0f, 0.0f, 0.0f}, Direction::E, 5, false, false},
    {{180.0f, -20.0f, 0.0f}, Direction::N, 9, false, false},
    {{220.0f, -40.0f, 0.0f}, Direction::S, 1, false, true},
};

const obskur::fx::PaletteSwap kGold{{
    {{96, 104, 124}, {120, 72, 24}},
    {{150, 160, 180}, {200, 140, 40}},
    {{212, 218, 230}, {250, 214, 96}},
}};

} // namespace

TEST_CASE("golden: equipment layers follow the body's frame in four directions") {
    auto engine = obskur::test::makeRenderEngine(kClear);
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                         "fixtures" / "aseprite"));
    using Sheet = obskur::anim::SpriteSheet;
    const auto body = engine->assets().loadNow<Sheet>("hero.json");
    const auto armour = engine->assets().loadNow<Sheet>("hero_armour.json");
    const auto sword = engine->assets().loadNow<Sheet>("hero_sword.json");
    REQUIRE(body.ready());
    REQUIRE(armour.ready());
    REQUIRE(sword.ready());

    // Equipment records: the armour twice (steel and gold through palette swap 1).
    std::vector<obskur::rpg::ItemDef> items(3);
    items[0].id = "mail";
    items[0].slot = "body";
    items[0].layer = "hero_armour.json";
    items[1] = items[0];
    items[1].id = "gold_mail";
    items[1].swap = 1;
    items[2].id = "sword";
    items[2].slot = "weapon";
    items[2].layer = "hero_sword.json";
    auto lib = obskur::rpg::ItemLibrary::build(items, {});
    REQUIRE(lib);

    auto& scene = engine->scene();
    scene.palette().setSwap(1, kGold);
    for (const Hero& h : kHeroes) {
        const auto e = scene.spawn(h.foot);
        scene.registry().emplace<obskur::scene::Sprite>(e);
        auto& a = scene.registry().emplace<obskur::anim::Animator>(e);
        a.sheet = body.id();
        a.play("walk", h.dir);
        auto& eq = scene.registry().emplace<obskur::rpg::Equipment>(e);
        auto& layers = scene.registry().emplace<obskur::scene::SpriteLayers>(e);
        // The sword first: slot order, not equip order, decides what is drawn on top.
        CHECK(obskur::rpg::equip(*lib, eq, "sword", nullptr, nullptr, &layers) ==
              obskur::rpg::EquipResult::Equipped);
        CHECK(obskur::rpg::equip(*lib, eq, h.gold ? "gold_mail" : "mail", nullptr, nullptr,
                                 &layers) == obskur::rpg::EquipResult::Equipped);
    }
    REQUIRE(engine->step(kSteps));
    CHECK(engine->renderStats().quads == 3 * std::size(kHeroes));

    // The CPU reference: body, armour (swapped for the gold hero), then sword, each frame
    // mirrored when flipped, with the pivot on the snapped foot point.
    Image expected(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kClear8);
    for (const Hero& h : kHeroes) {
        const obskur::anim::Frame& f = body->frames[static_cast<std::size_t>(h.expectedFrame)];
        const glm::ivec2 pivot =
            h.flipped ? glm::ivec2(f.size.x - 1 - f.pivot.x, f.pivot.y) : f.pivot;
        const glm::ivec2 pos = obskur::render::billboardSpritePos(h.foot, pivot);
        for (const Sheet* sheet : {&*body, &*armour, &*sword}) {
            const bool swapped = h.gold && sheet == &*armour;
            for (int y = 0; y < f.size.y; ++y) {
                for (int x = 0; x < f.size.x; ++x) {
                    const int sx = h.flipped ? f.size.x - 1 - x : x;
                    glm::u8vec4 t = sheet->albedo.at(f.pos.x + sx, f.pos.y + y);
                    if (!obskur::assets::isOpaque(t)) continue;
                    if (swapped) {
                        const glm::u8vec3 c =
                            obskur::fx::applyPalette({t.r, t.g, t.b}, nullptr, 0, &kGold);
                        t = {c.r, c.g, c.b, t.a};
                    }
                    expected.set(pos.x + x, pos.y + y, t);
                }
            }
        }
    }
    CHECK(engine->lastTarget() == expected);

    const auto golden = obskur::test::checkGolden("equipment_layers", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);

    // Taking the sword off removes its layer; the armour stays.
    auto& reg = scene.registry();
    const auto first = reg.view<obskur::rpg::Equipment>().front();
    CHECK(obskur::rpg::unequip(*lib, reg.get<obskur::rpg::Equipment>(first), "weapon", nullptr,
                               nullptr, &reg.get<obskur::scene::SpriteLayers>(first)));
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().quads == 3 * std::size(kHeroes) - 1);
}
