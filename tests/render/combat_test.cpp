// Combat feel (roadmap M12.7, ARCHITECTURE.md §15.6): two hits at fixed steps. The hit
// targets flash solid white for the flash time while the untouched one keeps its colours, and
// the damage numbers ("15" white, "23!" gold for the crit) rise over them in the UI. Both the
// target and the UI match their goldens; after the flash the targets draw as before.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/quad.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kClear{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

obskur::rpg::StatDef combatStat(std::string id, double value, bool resource = false) {
    obskur::rpg::StatDef d;
    d.id = std::move(id);
    d.value = value;
    d.resource = resource;
    d.deathAtZero = resource;
    return d;
}

obskur::rpg::Hit hit(entt::entity attacker, entt::entity target) {
    obskur::rpg::Hit h;
    h.attacker = attacker;
    h.target = target;
    return h;
}

} // namespace

TEST_CASE("golden: hit flash and damage numbers at fixed steps") {
    auto engine = obskur::test::makeRenderEngine(kClear);
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                         "fixtures" / "aseprite"));
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(engine->defaultUiFont());
    using Sheet = obskur::anim::SpriteSheet;
    const auto sheet = engine->assets().loadNow<Sheet>("hero.json");
    REQUIRE(sheet.ready());

    const std::vector<obskur::rpg::StatDef> defs{
        combatStat("hp", 100.0, true), combatStat("attack", 15.0), combatStat("defence", 0.0),
        combatStat("crit", 0.0)};
    auto statSheet = obskur::rpg::StatSheet::build(defs);
    REQUIRE(statSheet);
    const auto stats = std::make_shared<const obskur::rpg::StatSheet>(std::move(*statSheet));
    obskur::rpg::DamageRulesDef def;
    def.shake = 0.0; // keep the frame still so pixels can be compared in place
    auto rules = obskur::rpg::DamageRules::make(def);
    REQUIRE(rules);

    auto& scene = engine->scene();
    auto& reg = scene.registry();
    obskur::rpg::CombatSystem combat(scene, std::move(*rules));
    const auto actor = [&](glm::vec3 foot) {
        const auto e = scene.spawn(foot);
        reg.emplace<obskur::scene::Sprite>(e);
        auto& a = reg.emplace<obskur::anim::Animator>(e);
        a.sheet = sheet.id();
        a.play("walk", obskur::anim::Direction::S);
        a.playing = false;
        reg.emplace<obskur::rpg::Stats>(e, obskur::rpg::Stats{obskur::rpg::StatBlock(stats)});
        return e;
    };
    const auto hero = actor({60.0f, 40.0f, 0.0f});
    const auto striker = actor({60.0f, 80.0f, 0.0f});
    reg.get<obskur::rpg::Stats>(striker).block.setBase("crit", 1.0); // 15 × 1.5 = 22.5 → 23
    const auto slime = actor({120.0f, 20.0f, 0.0f});
    const auto bandit = actor({160.0f, 0.0f, 0.0f});
    const auto bystander = actor({200.0f, -20.0f, 0.0f});
    reg.get<obskur::scene::Sprite>(bandit).tint = {255, 180, 180, 255};

    REQUIRE(engine->step(1));
    const Image before = engine->lastTarget();

    scene.events().enqueue(hit(hero, slime));
    scene.events().enqueue(hit(striker, bandit));
    REQUIRE(engine->step(3));
    const Image& flashed = engine->lastTarget();
    CHECK(reg.get<obskur::rpg::Stats>(slime).block.current("hp") == doctest::Approx(85.0));
    CHECK(reg.get<obskur::rpg::Stats>(bandit).block.current("hp") == doctest::Approx(77.0));

    // Every pixel the hit targets drew is white now; the bystander's are as before.
    const obskur::anim::Frame& f = sheet->frames[0];
    const auto region = [&](glm::vec3 foot, auto&& check) {
        const glm::ivec2 pos = obskur::render::billboardSpritePos(foot, f.pivot);
        for (int y = 0; y < f.size.y; ++y) {
            for (int x = 0; x < f.size.x; ++x) {
                if (!obskur::assets::isOpaque(sheet->albedo.at(f.pos.x + x, f.pos.y + y))) continue;
                check(pos.x + x, pos.y + y);
            }
        }
    };
    int white = 0;
    int other = 0;
    for (const glm::vec3 foot : {glm::vec3{120.0f, 20.0f, 0.0f}, glm::vec3{160.0f, 0.0f, 0.0f}}) {
        region(foot, [&](int x, int y) {
            (flashed.at(x, y) == glm::u8vec4{255, 255, 255, 255} ? white : other) += 1;
        });
    }
    CHECK(white > 0);
    CHECK(other == 0);
    int same = 0;
    int changed = 0;
    region({200.0f, -20.0f, 0.0f},
           [&](int x, int y) { (flashed.at(x, y) == before.at(x, y) ? same : changed) += 1; });
    CHECK(same > 0);
    CHECK(changed == 0);
    (void)bystander;

    const auto target =
        obskur::test::checkGolden("combat_flash", flashed, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(target.passed, target.message);
    const auto ui = obskur::test::checkGolden("combat_numbers", engine->lastUi(), 0,
                                              obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(ui.passed, ui.message);

    // Change the amount during the same flash. Zero restores both actors'
    // original pixels, including the red tint on the bandit.
    auto settings = engine->settings();
    const auto full = flashed;
    settings.flashIntensity = .5f;
    engine->setSettings(settings);
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastTarget() == full);
    CHECK_FALSE(engine->lastTarget() == before);
    settings.flashIntensity = 0;
    engine->setSettings(settings);
    REQUIRE(engine->step(1));
    REQUIRE(reg.get<obskur::scene::Sprite>(bandit).flash);
    CHECK(engine->lastTarget() == before);
    settings.flashIntensity = 1;
    engine->setSettings(settings);
    // After the flash (0.1 s) the targets draw in their own colours again.
    REQUIRE(engine->step(6));
    CHECK(engine->lastTarget() == before);
    CHECK(reg.get<obskur::scene::Sprite>(bandit).tint == glm::u8vec4{255, 180, 180, 255});
    // The numbers are gone after their 0.8 s.
    REQUIRE(engine->step(48));
    CHECK(reg.view<obskur::rpg::DamageNumber>().empty());
}

TEST_CASE("detail brushes: combat recording replays on the decorated meadow") {
    using namespace obskur;
    input::InputRecording recording;
    std::vector<std::uint64_t> hashes;
    std::vector<double> health;
    for (bool decorated : {false, true}) {
        auto engine = test::makeRenderEngine(kClear);
        auto& vfs = engine->assets().vfs();
        const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
        REQUIRE(vfs.mount(src / "assets"));
        REQUIRE(vfs.mount(src / "tests/fixtures/meadow"));
        REQUIRE(engine->loadMap(decorated ? "details.tmj" : "meadow.tmj"));
        engine->assets().waitAll();
        test::setCameraTopLeft(*engine, {-160, 422});
        auto& world = engine->scene();
        CHECK(world.map().cover().empty() == !decorated);
        CHECK(world.map().decor().size() == (decorated ? 3u : 0u));
        std::vector<rpg::StatDef> defs{combatStat("hp", 100, true), combatStat("attack", 15),
                                       combatStat("defence", 0), combatStat("crit", .5)};
        auto sheet = rpg::StatSheet::build(defs);
        REQUIRE(sheet);
        auto stats = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
        rpg::DamageRulesDef def;
        def.shake = def.hitstop = def.knockback = 0;
        auto rules = rpg::DamageRules::make(def);
        REQUIRE(rules);
        rpg::CombatSystem combat(world, std::move(*rules));
        const auto hero = world.spawn({480, 512, 0});
        const auto target = world.spawn({496, 512, 0});
        for (auto e : {hero, target})
            world.registry().emplace<rpg::Stats>(e, rpg::Stats{rpg::StatBlock(stats)});
        if (decorated)
            engine->playRecording(recording);
        else
            engine->startRecording();
        int attacks = 0;
        for (int i = 0; i < 36; ++i) {
            if (!decorated) {
                constexpr std::uint16_t keyJ = 13;
                if (i % 12 == 2) engine->inputDevices().keyDown(keyJ);
                if (i % 12 == 3) engine->inputDevices().keyUp(keyJ);
            }
            REQUIRE(engine->step(1));
            if (world.input().pressed("attack")) {
                ++attacks;
                world.events().enqueue(hit(hero, target));
            }
            if (decorated && i == 0) {
                const auto golden = test::checkGolden("meadow_details", engine->lastTarget(), 0,
                                                      test::defaultGoldenConfig());
                CHECK_MESSAGE(golden.passed, golden.message);
            }
            const auto hash = scene::stateHash(world);
            const auto hp = world.registry().get<rpg::Stats>(target).block.current("hp");
            if (!decorated) {
                hashes.push_back(hash);
                health.push_back(hp);
            } else {
                CHECK(hash == hashes.at(std::size_t(i)));
                CHECK(hp == health.at(std::size_t(i)));
            }
        }
        CHECK(attacks == 3);
        CHECK(world.registry().get<rpg::Stats>(target).block.current("hp") <= 55);
        if (!decorated) {
            recording = engine->stopRecording();
            REQUIRE(recording.size() == 36);
        }
    }
}

TEST_CASE("enemy attack warnings follow the camera and clear with the action") {
    namespace rpg = obskur::rpg;
    auto engine = obskur::test::makeRenderEngine(kClear);
    obskur::test::setCameraTopLeft(*engine, {-160, -90});
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    const auto actor = scene.spawn({0, 0, 0});
    const auto target = scene.spawn({16, 0, 0});
    auto& action = reg.emplace<rpg::Abilities>(actor);
    auto& body = reg.emplace<obskur::physics::Body>(target);
    body.radius = 4;
    REQUIRE(engine->step(1));
    const Image empty = engine->lastUi();
    auto& intent = reg.emplace<rpg::AttackIntent>(actor);
    intent.target = target;
    intent.aim = {16, 0, 0};
    intent.radius = 20;
    intent.area = true;
    action.phase = rpg::AbilityPhase::Startup;
    REQUIRE(engine->step(1));
    const Image dashed = engine->lastUi();
    CHECK_FALSE(dashed == empty);
    REQUIRE(engine->audio());
    CHECK(engine->audio()->voiceCount() == 0); // no engine assets mounted yet
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    reg.patch<rpg::AttackIntent>(actor);
    REQUIRE(engine->step(1));
    CHECK(engine->audio()->voiceCount() == 1);
    CHECK(engine->lastUi() == dashed);
    body.radius = 8;
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastUi() == dashed);
    body.radius = 4;
    obskur::test::setCameraTopLeft(*engine, {-152, -90});
    REQUIRE(engine->step(1));
    const Image shifted = engine->lastUi();
    CHECK_FALSE(shifted == dashed);
    int different = 0;
    for (int y = 0; y < shifted.height; ++y)
        for (int x = 0; x + 8 < shifted.width; ++x)
            if (shifted.at(x, y) != dashed.at(x + 8, y)) ++different;
    CHECK(different == 0);
    action.phase = rpg::AbilityPhase::Active;
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastUi() == shifted);
    CHECK_FALSE(engine->lastUi() == empty);
    intent.area = false;
    intent.projectile = true;
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastUi() == empty);
    intent.projectile = false;
    intent.melee = true;
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastUi() == empty);
    action.phase = rpg::AbilityPhase::Recovery;
    REQUIRE(engine->step(1));
    CHECK(engine->lastUi() == empty);
    action.phase = rpg::AbilityPhase::Startup;
    reg.remove<rpg::AttackIntent>(actor);
    REQUIRE(engine->step(1));
    CHECK(engine->lastUi() == empty);
}
