#include "app/game_project.hpp"
#include "app/options_screen.hpp"
#include "render/gbuffer.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/scene/state_hash.hpp"
#include "support/golden.hpp"

#include <algorithm>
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

TEST_CASE("lighting cards relight the orchard from shared presets and a local override") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    for (int density : {1, 4}) {
        const std::string profile = density == 1 ? "classic" : "dense";
        CAPTURE(profile);
        auto desc =
            playerMain({}, nullptr,
                       (src / (density == 1 ? "games/courtyard" : "games/courtyard-dusk")).string(),
                       (src / "assets").string());
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
        REQUIRE(engine);
        REQUIRE(desc.start);
        desc.start(*engine);
        auto& world = engine->scene();
        auto& reg = world.registry();
        world.camera().stopFollowing();
        engine->camera().position = {0, 132};
        auto warden = engine->spawnPrefab("prefabs/Warden.json", {141, 177, 16});
        REQUIRE(reg.valid(warden));
        engine->assets().waitAll();
        REQUIRE(engine->step(3));
        const auto& vfs = engine->assets().vfs();
        const auto options = vfs.list("environments", ".json");
        auto load = [&](const std::string& name) {
            const auto path = "environments/" + name + ".json";
            CAPTURE(path);
            REQUIRE(std::find(options.begin(), options.end(), path) != options.end());
            std::string why;
            REQUIRE_MESSAGE(engine->loadEnvironment(path, &why), why);
            REQUIRE(engine->environmentPath() == path);
        };
        auto card = [&](const std::string& name) {
            CAPTURE(name);
            REQUIRE(engine->step(1));
            REQUIRE(engine->lastTarget().width == 240 * density);
            auto config = test::defaultGoldenConfig();
            auto key = "lighting_" + profile + "_" + name;
            if (name == "daylight") {
                // Only the original review test owns these approved frames.
                config.update = false;
                key = "orchard_" + profile + "_day";
            }
            auto result = test::checkGolden(key, engine->lastTarget(), 0, config);
            CHECK_MESSAGE(result.passed, result.message);
        };
        load("daylight");
        card("daylight");
        auto day = world.environment();
        const auto dayFrame = engine->lastTarget();
        // Keep the staging and camera fixed while switching between all three.
        load("indoor");
        card("indoor");
        CHECK(engine->lastTarget() != dayFrame);
        REQUIRE(engine->gradingLut(world.environment().gradeLut));
        load("orchard-dusk");
        card("dusk");
        const auto dusk = world.environment();
        const auto duskFrame = engine->lastTarget();
        CHECK(duskFrame != dayFrame);
        std::string why;
        CHECK_FALSE(engine->loadEnvironment("environments/missing.json", &why));
        CHECK_FALSE(why.empty());
        CHECK(world.environment() == dusk);
        CHECK(engine->environmentPath() == "environments/orchard-dusk.json");

        const auto patch = vfs.readText("environments/zones/porch.json");
        REQUIRE(patch);
        world.setZones({scene::Zone{.name = "Porch",
                                    .polygon = {{100, 100}, {164, 100}, {164, 164}, {100, 164}},
                                    .fade = 16,
                                    .environment = *patch}});
        card("porch");
        CHECK(world.zonedEnvironment().exposure == .3f);
        CHECK(world.zonedEnvironment().timeOfDay == dusk.timeOfDay);
        CHECK(engine->lastTarget() != duskFrame);
        CHECK(world.environment() == dusk);
        load("daylight");
        CHECK(world.environment() == day);
        CHECK(world.zonedEnvironment().bloomCap == .04f);
        CHECK(world.zonedEnvironment().timeOfDay == day.timeOfDay);
        world.setZones({});
        REQUIRE(engine->step(1));
        CHECK(engine->lastTarget() == dayFrame);

        // Add the M18 emissive canopy and projected window for the contribution views.
        entt::entity tree = entt::null;
        for (auto [e, n] : reg.view<scene::Name>().each()) {
            if (n.name == "tree2") tree = e;
            if (n.name == "doorlight") {
                auto& lamp = reg.get<scene::Light>(e);
                lamp.intensity = 3;
                lamp.falloff = 3;
                lamp.shadows = true;
            }
        }
        REQUIRE(reg.valid(tree));
        const auto p = reg.get<scene::Transform>(tree);
        reg.get<scene::Sprite>(tree).visible = false;
        auto ember = engine->spawnPrefab("prefabs/EmberTree.json", {p.x, p.y, p.z});
        REQUIRE(reg.valid(ember));
        reg.get<scene::BlobShadow>(ember).enabled = false;
        REQUIRE(reg.valid(engine->spawnPrefab("prefabs/WindowPool.json", {187, 144, 16})));
        engine->assets().waitAll();
        load("orchard-dusk");
        card("lit");
        CHECK(engine->lastTarget() != duskFrame);
        if (density == 1) {
            for (auto view : {render::DebugView::Normals, render::DebugView::Emissive,
                              render::DebugView::Nearness, render::DebugView::Light}) {
                engine->setDebugView(view);
                card(std::string(render::debugViewName(view)));
            }
        }
    }
}

TEST_CASE("accessibility review keeps German captions and focus readable over both orchards") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    const auto* capture = SDL_getenv("OBSKUR_ACCESSIBILITY_REVIEW");
    for (int density : {1, 4}) {
        const std::string profile = density == 1 ? "classic" : "dense";
        CAPTURE(profile);
        auto game = src / (density == 1 ? "games/courtyard" : "games/courtyard-dusk");
        auto desc = playerMain({}, nullptr, game.string(), (src / "assets").string());
        desc.window.width = 960;
        desc.window.height = 540;
        desc.render.resolution = {960, 540};
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        auto e = Engine::create(desc, {.hidden = true, .captureFrames = true});
        REQUIRE(e);
        REQUIRE(desc.start);
        desc.start(*e);
        auto& world = e->scene();
        world.camera().stopFollowing();
        // Put the caption directly across the illuminated crown, with both
        // profiles using the same camera and light in world coordinates.
        e->camera().position = {0, 132};
        auto tree = e->spawnPrefab("prefabs/EmberTree.json", {180, 226, 0});
        REQUIRE(world.registry().valid(tree));
        e->assets().waitAll();
        REQUIRE(e->loadEnvironment("environments/orchard-dusk.json"));
        world.environment().bloomIntensity = .85f;
        const auto glow = world.spawn({180, 226, 44});
        world.registry().emplace<scene::Light>(
            glow, scene::Light{.color = {255, 202, 104, 255}, .intensity = 4.f, .radius = 56.f});
        REQUIRE(e->setLocale("de"));
        auto settings = e->settings();
        settings.highContrast = settings.subtitles = settings.reducedMotion = true;
        settings.uiSafeInset = 4;
        settings.uiScale = 3;
        e->setSettings(settings);
        auto speaker = world.spawn({160, 160, 20});
        world.registry().get_or_emplace<scene::Name>(speaker).name = "Linde";
        e->bark(speaker, "[wave]Vorsicht![/wave] Die Glocke läutet am alten Kapellentor.", 6);
        REQUIRE(e->step(3));
        CHECK(e->uiLayout().integerScale == 3);
        auto snapshot = [&](const std::string& phase) {
            const auto key = "accessibility_" + phase;
            if (density == 1) {
                const auto check =
                    test::checkGolden(key, e->lastUi(), 0, test::defaultGoldenConfig());
                CHECK_MESSAGE(check.passed, check.message);
            }
            if (capture) {
                const std::filesystem::path dir(capture);
                std::filesystem::create_directories(dir);
                REQUIRE(assets::savePng(e->lastFrame(), dir / (profile + "-" + phase + ".png")));
            }
        };
        snapshot("captions");
        const auto text = e->lastUi();
        REQUIRE(e->step(2));
        CHECK(e->lastUi() == text);
        auto& menu = pushOptionsScreen(*e);
        REQUIRE(e->step(1));
        REQUIRE(menu.setFocus("options.interface"));
        menu.focus()->activate();
        REQUIRE(e->step(1));
        auto* panel = e->uiStack().top();
        REQUIRE(panel);
        REQUIRE(panel->setFocus("interface.numbers"));
        REQUIRE(e->step(1));
        const auto& focus = panel->focus()->rect();
        CHECK(e->lastUi().at(focus.pos.x, focus.pos.y) == ui::Colour{255, 231, 96, 255});
        snapshot("focus");
        e->uiStack().pop();
        e->uiStack().pop();
        settings.uiScale = 2;
        e->setSettings(settings);
        REQUIRE(e->step(1));
        CHECK(e->uiLayout().integerScale == 2);
        CHECK(e->lastUi().width == 480);
        CHECK(e->worldLayout().targetSize.x == 240 * density);
    }
}
