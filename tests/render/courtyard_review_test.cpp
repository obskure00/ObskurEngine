#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"
#include "support/golden.hpp"

#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace obskur;

void encounter(Engine& engine, entt::entity hero, entt::entity enemy) {
    auto& scene = engine.scene();
    auto& reg = scene.registry();
    auto& quests = engine.quests();
    REQUIRE(quests.start("bell"));
    std::vector<rpg::StatDef> defs;
    for (auto name : {"hp", "attack", "defence", "crit"}) {
        rpg::StatDef stat;
        stat.id = name;
        stat.resource = stat.deathAtZero = stat.id == "hp";
        stat.value = stat.resource ? 30 : stat.id == "attack" ? 15 : 0;
        defs.push_back(stat);
    }
    auto sheet = rpg::StatSheet::build(defs);
    REQUIRE(sheet);
    auto stats = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
    for (auto actor : {hero, enemy})
        reg.emplace<rpg::Stats>(actor, rpg::Stats{rpg::StatBlock(stats)});
    reg.emplace<rpg::Enemy>(enemy).def = "warden";
    rpg::DamageRulesDef def;
    def.shake = def.hitstop = def.knockback = 0;
    auto rules = rpg::DamageRules::make(def);
    REQUIRE(rules);
    rpg::addStatSystems(scene);
    rpg::CombatSystem combat(scene, std::move(*rules));
    rpg::EnemySystem enemies(scene, nullptr);
    rpg::Hit hit;
    hit.attacker = hero;
    hit.target = enemy;
    for (int hp : {15, 0}) {
        scene.events().enqueue(hit);
        REQUIRE(engine.step(12));
        CHECK(reg.get<rpg::Stats>(enemy).block.current("hp") == hp);
        CHECK(reg.all_of<rpg::Dead>(enemy) == (hp == 0));
        CHECK(reg.get<rpg::Enemy>(enemy).defeated == (hp == 0));
        CHECK(quests.state("bell") == (hp ? rpg::QuestState::Active : rpg::QuestState::Completed));
    }
}

TEST_CASE("courtyard review connects both art profiles to the same encounter") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    const auto* capture = SDL_getenv("OBSKUR_COURTYARD_PAN");
    std::optional<std::uint64_t> reference;
    for (int density : {1, 4}) {
        const std::string name = density == 1 ? "classic" : "dense";
        CAPTURE(name);
        const auto game = src / (density == 1 ? "games/courtyard" : "games/courtyard-dusk");
        auto desc = playerMain({}, nullptr, game.string(), (src / "assets").string());
        // Mount the quest before project startup. Workers may already be reading
        // map assets when start returns, so changing the VFS then is unsafe.
        desc.assets.folders.push_back((src / "tests/fixtures/courtyard").string());
        desc.render.resolution = {1280, 720};
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        desc.window.width = 1280;
        desc.window.height = 720;
        auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
        REQUIRE(engine);
        REQUIRE(desc.start);
        desc.start(*engine);
        auto& world = engine->scene();
        auto& reg = world.registry();
        world.camera().stopFollowing();
        REQUIRE(engine->players().size() == 1);
        auto hero = engine->players().front();
        auto enemy = engine->spawnPrefab("prefabs/Warden.json", {141, 177, 16});
        REQUIRE(reg.valid(enemy));
        engine->assets().waitAll();
        entt::entity gate = entt::null;
        for (auto [e, n] : reg.view<scene::Name>().each())
            if (n.name == "chapel3") gate = e;
        REQUIRE(reg.valid(gate));
        auto& env = world.environment();
        env.timeOfDay = 12;
        env.sunIntensity = .92f;
        engine->camera().position = {0, 132};
        REQUIRE(engine->step(3));
        auto golden = [&](const std::string& phase) {
            auto result = test::checkGolden("orchard_" + name + "_" + phase, engine->lastTarget(),
                                            0, test::defaultGoldenConfig());
            CHECK_MESSAGE(result.passed, result.message);
        };
        golden("day");
        env.timeOfDay = 19;
        env.skyColor = {151, 167, 255};
        env.groundColor = {120, 103, 158};
        env.ambient = .85f;
        env.sunIntensity = .1f;
        env.bloomIntensity = .7f;
        const auto lamp = world.spawn({153, 175, 42});
        reg.emplace<scene::Light>(
            lamp, scene::Light{.color = {118, 240, 255, 255}, .intensity = 2.8f, .radius = 45.f});
        const auto glow = world.spawn({178, 136, 50});
        reg.emplace<scene::Light>(
            glow, scene::Light{.color = {255, 174, 94, 255}, .intensity = 3.f, .radius = 62.f});
        std::filesystem::path dir;
        if (capture) {
            dir = std::filesystem::path(capture) / name;
            REQUIRE(std::filesystem::create_directories(dir));
        }
        for (int i = 0; i <= 48; ++i) {
            CAPTURE(i);
            const float x = float(i - 24) * .5f;
            engine->camera().position = {x, 132};
            REQUIRE(engine->step(1));
            const auto& camera = engine->cameraView();
            CHECK(camera.origin.x ==
                  static_cast<int>(std::floor(x * float(density) + .5f)) - 120 * density);
            CHECK(engine->lastTarget().width == 240 * density);
            for (auto actor : {hero, enemy, gate}) {
                CAPTURE(static_cast<unsigned>(actor));
                const auto& p = reg.get<scene::Transform>(actor);
                auto at =
                    render::worldToWindow(engine->worldLayout(), camera, {p.x, p.y, p.z + 14});
                auto pixel = render::windowToFramebuffer(engine->worldLayout(), camera, at + .5f);
                REQUIRE(pixel);
                REQUIRE(engine->pickEntity(*pixel) == actor);
            }
            if (i == 24) golden("dusk");
            if (capture)
                REQUIRE(assets::savePng(engine->lastTarget(), dir / (std::to_string(i) + ".png")));
        }
        // Two overlapping opaque silhouettes. The same rider pixel must switch
        // owners when the warden crosses the rider's depth plane.
        auto& foot = reg.get<scene::Transform>(enemy);
        const auto start = foot;
        for (bool front : {false, true}) {
            CAPTURE(front);
            foot.x = foot.y = front ? 164.f : 156.f;
            REQUIRE(engine->step(1));
            const auto& layout = engine->worldLayout();
            const auto& camera = engine->cameraView();
            const auto at = render::worldToWindow(layout, camera, {160, 160, 30});
            const auto pixel = render::windowToFramebuffer(layout, camera, at + .5f);
            REQUIRE(pixel);
            CHECK(engine->pickEntity(*pixel) == (front ? enemy : hero));
        }
        foot = start;
        engine->inputDevices().keyDown(SDL_SCANCODE_D);
        REQUIRE(engine->step(6));
        engine->inputDevices().keyUp(SDL_SCANCODE_D);
        encounter(*engine, hero, enemy);
        auto hash = scene::stateHash(world);
        if (!reference) reference = hash;
        CHECK(hash == *reference);
    }
}
} // namespace
