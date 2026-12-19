// Sprite layers and equipment (roadmap M12.5, ARCHITECTURE.md §15.4): a hero wearing armour and
// a sword in all four directions. The layer sheets share the hero sheet's layout, so the body's
// Animator drives them; they draw at the body's depth in slot order, and a palette swap gives a
// gold variant of the same armour sheet. The frame matches a CPU composite and the golden.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/quad.hpp"
#include "rpg/items/equipment.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/composition.hpp"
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

TEST_CASE(
    "outfit: equipped layers and mirrored hand offsets match the Inspector in eight facings") {
    using namespace obskur;
    using anim::SpriteSheet;
    auto engine = test::makeRenderEngine(kClear);
    auto& assets = engine->assets();
    REQUIRE(
        assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/aseprite"));
    auto body = *assets.loadNow<SpriteSheet>("hero.json");
    auto sword = *assets.loadNow<SpriteSheet>("hero_sword.json");
    auto mail = assets.loadNow<SpriteSheet>("hero_armour.json");
    REQUIRE(mail.ready());
    auto hair = body;
    auto cloak = body;
    auto shield = body;
    for (auto* layer : {&hair, &cloak, &shield})
        layer->albedo = Image(body.albedo.width, body.albedo.height);
    for (std::size_t i = 0; i < body.frames.size(); ++i) {
        auto& frame = body.frames[i];
        frame.slices.clear();
        frame.slices.push_back({"attach:hand", {}, {9, 14}, {}});
        frame.slices.push_back({"attach:guard", {}, {4, 15}, {}});
        sword.frames[i].slices = {{"attach:hand", {}, {8, 14}, "weapon n=-3 nw=-3 ne=-3"}};
        shield.frames[i].slices = {{"attach:guard", {}, {5, 15}, "offhand n=-4 ne=-4 nw=-4 e=-4"}};
        cloak.frames[i].slices = {{"attach:hand", {}, {9, 14}, "back n=6 ne=6 nw=6"}};
        const auto put = [&](SpriteSheet& part, int x, int y, glm::u8vec4 colour) {
            part.albedo.set(frame.pos.x + x, frame.pos.y + y, colour);
        };
        for (int x = 4; x <= 11; ++x) {
            put(hair, x, 4, {130, 74, 43, 255});
            put(hair, x, 5, {203, 126, 60, 255});
            for (int y = 10; y <= 19; ++y) put(cloak, x, y, {114, 36, 64, 255});
        }
        for (int x = 3; x <= 7; ++x)
            for (int y = 11; y <= 16; ++y)
                put(shield, x, y,
                    (x == 3 || x == 7 || y == 11 || y == 16) ? glm::u8vec4(211, 162, 69, 255)
                                                             : glm::u8vec4(45, 76, 108, 255));
    }
    const auto actorSheet = assets.add<SpriteSheet>("base.json", std::move(body));
    const auto blade = assets.add<SpriteSheet>("blade.json", std::move(sword));
    const auto locks = assets.add<SpriteSheet>("hair.json", std::move(hair));
    const auto cape = assets.add<SpriteSheet>("cape.json", std::move(cloak));
    const auto buckler = assets.add<SpriteSheet>("buckler.json", std::move(shield));
    REQUIRE(blade.ready());
    REQUIRE(locks.ready());
    REQUIRE(cape.ready());
    REQUIRE(buckler.ready());
    std::vector<rpg::ItemDef> items;
    const auto item = [&](std::string id, std::string slot, std::string path, int swap = 0) {
        auto& def = items.emplace_back();
        def.id = std::move(id);
        def.slot = std::move(slot);
        def.layer = std::move(path);
        def.swap = swap;
    };
    item("iron", "body", "hero_armour.json");
    item("gold", "body", "hero_armour.json", 1);
    item("hair", "head", "hair.json");
    item("cloak", "back", "cape.json");
    item("sword", "weapon", "blade.json");
    item("shield", "offhand", "buckler.json");
    const auto book = rpg::ItemLibrary::build(items, {});
    REQUIRE(book);
    auto& level = engine->scene();
    level.palette().setSwap(1, kGold);
    auto& reg = level.registry();
    const auto e = level.spawn({170, 10, 0});
    auto& sprite = reg.emplace<scene::Sprite>(e);
    auto& a = reg.emplace<anim::Animator>(e);
    a.sheet = actorSheet.id();
    a.play("walk");
    a.playing = false;
    auto& gear = reg.emplace<rpg::Equipment>(e);
    auto& layers = reg.emplace<scene::SpriteLayers>(e);
    const auto wear = [&](const char* id) {
        REQUIRE(rpg::equip(*book, gear, id, nullptr, nullptr, &layers) ==
                rpg::EquipResult::Equipped);
    };
    wear("hair");
    wear("cloak");
    wear("sword");
    Image plate(8 * 32, 3 * 32, kClear8);
    for (int row = 0; row < 3; ++row) {
        if (row == 0) wear("iron");
        if (row == 1) {
            wear("gold");
            wear("shield");
        }
        if (row == 2) REQUIRE(rpg::unequip(*book, gear, "weapon", nullptr, nullptr, &layers));
        for (int i = 0; i < 8; ++i) {
            CAPTURE(row);
            CAPTURE(i);
            a.direction = static_cast<Direction>(i);
            REQUIRE(engine->step(1));
            const auto doll =
                anim::paperDoll(assets, *actorSheet, anim::currentFrame(a, *actorSheet),
                                a.direction, sprite, layers, level.palette());
            REQUIRE(doll.warnings.empty());
            REQUIRE(doll.order.size() == layers.layers.size() + 1);
            if (a.direction == Direction::N) CHECK(doll.order.back() == "back");
            if (a.direction == Direction::S && row > 0) CHECK(doll.order.back() == "offhand");
            Image expected(test::kFrameWidth, test::kFrameHeight, kClear8);
            for (int y = 0; y < doll.image.height; ++y)
                for (int x = 0; x < doll.image.width; ++x) {
                    const auto t = doll.image.at(x, y);
                    if (!assets::isOpaque(t)) continue;
                    expected.set(160 - doll.pivot.x + x, 89 - doll.pivot.y + y, t);
                    plate.set(32 * i + 16 - doll.pivot.x + x, 32 * row + 27 - doll.pivot.y + y, t);
                }
            CHECK(engine->lastTarget() == expected);
        }
    }
    const auto golden = test::checkGolden("outfit", plate, 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // A bad grip must skip just the affected slot. Even with the whole body
    // left of the viewport, the point of an extended lance remains visible.
    auto lance = *actorSheet;
    lance.albedo = Image(lance.albedo.width, lance.albedo.height);
    for (auto& f : lance.frames) {
        f.slices = {{"attach:hand", {}, {0, 14}, "weapon"}};
        lance.albedo.set(f.pos.x + f.size.x - 1, f.pos.y + 14, {255, 255, 255, 255});
    }
    const auto tip = assets.add<SpriteSheet>("lance.json", std::move(lance));
    auto broken = *actorSheet;
    for (auto& f : broken.frames) f.slices = {{"attach:missing", {}, {}, "offhand"}};
    const auto faulty = assets.add<SpriteSheet>("faulty.json", std::move(broken));
    REQUIRE(tip.ready());
    REQUIRE(faulty.ready());
    layers.layers.clear();
    layers.set({.name = "offhand", .path = "faulty.json"});
    layers.set({.name = "weapon", .path = "lance.json"});
    a.direction = Direction::E;
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().quads == 2);
    const int left = sprite.pivot.x - sprite.srcSize.x;
    level.teleport(e, {90.f + float(left) * 0.5f, 90.f - float(left) * 0.5f, 0});
    REQUIRE(engine->step(1));
    Image edge(test::kFrameWidth, test::kFrameHeight, kClear8);
    edge.set(8, 89 - sprite.pivot.y + 14, {255, 255, 255, 255});
    CHECK(engine->lastTarget() == edge);
    level.teleport(e, {170, 10, 0});
    engine->select(e);
    engine->setEditorPanels(false, false, false, true);
    engine->setOverlayVisible(true);
    REQUIRE(engine->step(2));
    CHECK(a.position == 0);
}
