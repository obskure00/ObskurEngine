#include "app/game_project.hpp"
#include "gfx/texture_memory.hpp"
#include "render/atlas.hpp"
#include "render_fixture.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/particles/particles.hpp"
#include "support/golden.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace obskur;
namespace fs = std::filesystem;

// Opt in to wall times including the regular test's GPU readback. Zero steps
// draws the exact comparison pose without shifting the rest of the playthrough.
void sampleView(Engine& e, const char* view, int ticks) {
    const auto& memory = gfx::textureMemory();
    const auto atlas = memory.byGroup[static_cast<std::size_t>(gfx::TextureGroup::Atlas)];
    std::cout << view << " ";
    using Clock = std::chrono::steady_clock;
    std::vector<double> frames;
    for (int i = 0; i < 65; ++i) {
        const auto start = Clock::now();
        REQUIRE(e.step(ticks));
        const auto end = Clock::now();
        if (i >= 5)
            frames.push_back(std::chrono::duration<double, std::milli>(end - start).count());
    }
    std::cout << "Timed sprites " << e.renderStats().sceneSprites << ", particles "
              << e.renderStats().particles << ", quads " << e.renderStats().quads << '\n';
    std::sort(frames.begin(), frames.end());
    std::cout << "Chapel 60 frames with readback, median " << (frames[29] + frames[30]) * .5
              << " ms, p95 " << frames[56] << " ms, texture bytes " << memory.current << ", atlas "
              << atlas << '\n';
}

struct Pilgrimage {
    std::unique_ptr<Engine> engine;
    fs::path out, project;
    std::string lines;
    bool compare = false;
    bool dense;
    explicit Pilgrimage(const char* route, int scale = 2, bool painterly = false,
                        const fs::path& trial = {})
        : dense(painterly) {
        // CTest can launch this case in a fresh process. SDL must be ready
        // before Window::create requests the engine's GL 3.3 core attributes.
        if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
        const fs::path source(OBSKUR_SOURCE_DIR);
        out = fs::temp_directory_path() / "obskur_render_tests" / route;
        fs::remove_all(out);
        fs::create_directories(out);
        project = source / "games/chapel";
        if (!trial.empty()) {
            project = trial / (dense ? "Painterly" : "Classic");
        } else if (dense) {
            const auto staged = out / "game";
            fs::copy(project, staged, fs::copy_options::recursive);
            fs::copy(source / "art/chapel/painterly", staged,
                     fs::copy_options::recursive | fs::copy_options::overwrite_existing);
            project = staged;
        }
        open(scale);
        press(SDL_SCANCODE_RETURN);
        REQUIRE(engine->step(3));
    }
    void open(int scale) {
        engine.reset();
        const fs::path source(OBSKUR_SOURCE_DIR);
        auto desc = playerMain({}, nullptr, project.string(), (source / "assets").string());
        desc.window.width = (dense ? 640 : 240) * scale;
        desc.window.height = (dense ? 360 : 135) * scale;
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        engine =
            Engine::create(desc, {.hidden = true, .captureFrames = true, .prefPath = out.string()});
        REQUIRE(engine);
        desc.start(*engine);
        engine->assets().waitAll();
        REQUIRE(engine->step(2));
        screen("title");
    }
    void screen(std::string_view name) const {
        REQUIRE(engine->uiStack().top());
        CAPTURE(name);
        REQUIRE(engine->uiStack().top()->name() == name);
    }
    int count(const char* item) const {
        return engine->scene().registry().get<rpg::Inventory>(player()).count(item);
    }
    void trade(bool funded) {
        CHECK(count("gold") == (funded ? 5 : 0));
        press(SDL_SCANCODE_E);
        screen("shop");
        press(SDL_SCANCODE_DOWN);
        for (int i = 0; i < 2; ++i) {
            press(SDL_SCANCODE_RETURN);
            CHECK(count("gold") == 0);
            CHECK(count("ribbon") == (funded ? 1 : 0));
        }
        press(SDL_SCANCODE_ESCAPE);
        REQUIRE(engine->uiStack().empty());
    }
    void saveAndReopen() {
        auto options = engine->settings();
        options.highContrast = options.subtitles = options.reducedMotion = options.numberedSlots =
            true;
        engine->setSettings(options);
        REQUIRE(engine->saveSettings());
        press(SDL_SCANCODE_ESCAPE);
        screen("pause");
        for (int i = 0; i < 4; ++i) press(SDL_SCANCODE_DOWN);
        press(SDL_SCANCODE_RETURN);
        screen("save");
        press(SDL_SCANCODE_RETURN);
        REQUIRE(fs::exists(out / "slot1.json"));
        open(2);
        press(SDL_SCANCODE_DOWN);
        press(SDL_SCANCODE_RETURN);
        screen("load");
        press(SDL_SCANCODE_RETURN);
        REQUIRE(engine->step(60));
        REQUIRE(engine->uiStack().empty());
        REQUIRE(engine->tiledMap()->path == "maps/nave.tmj");
        const auto& restored = engine->settings();
        CHECK(restored.highContrast);
        CHECK(restored.subtitles);
        CHECK(restored.numberedSlots);
        CHECK(restored.reducedMotion);
    }
    void dieAndContinue() {
        walkTo(165.f);
        REQUIRE(engine->step(650));
        screen("game_over");
        press(SDL_SCANCODE_RETURN);
        REQUIRE(engine->step(4));
        REQUIRE(engine->uiStack().empty());
        REQUIRE(engine->tiledMap()->path == "maps/crypt.tmj");
        const auto& reg = engine->scene().registry();
        CHECK(reg.get<rpg::Stats>(player()).block.current("hp") == 24);
        REQUIRE(engine->world().flag("chapel.challenge"));
        CHECK_FALSE(engine->world().flag("chapel.free"));
        CHECK(engine->settings().highContrast);
    }
    void press(SDL_Scancode code, int ticks = 1) {
        auto& keys = engine->inputDevices();
        const auto key = static_cast<std::uint16_t>(code);
        keys.keyDown(key);
        REQUIRE(engine->step(ticks));
        keys.keyUp(key);
        REQUIRE(engine->step(1));
    }
    entt::entity player() const {
        const auto players = engine->players();
        REQUIRE(players.size() == 1);
        return players.front();
    }
    float x() const { return engine->scene().registry().get<scene::Transform>(player()).x; }
    void walkTo(float target) {
        for (int i = 0; i < 32 && x() < target; ++i) press(SDL_SCANCODE_D, 4);
        REQUIRE(x() >= target);
    }
    void travel(std::string_view destination, SDL_Scancode direction = SDL_SCANCODE_D) {
        for (int i = 0; i < 9 && !engine->transitioning(); ++i) press(direction, 10);
        REQUIRE(engine->transitioning());
        engine->assets().waitAll();
        REQUIRE(engine->step(70));
        REQUIRE(engine->tiledMap()->path == destination);
    }
    void plate(const char* name) {
        engine->assets().waitAll();
        REQUIRE(engine->step(3));
        REQUIRE(assets::savePng(engine->lastTarget(), out / name));
    }
    void finishTalking() {
        lines.clear();
        for (int i = 0; i < 12 && engine->dialogue().active(); ++i) {
            lines += engine->dialogue().view().text;
            press(SDL_SCANCODE_RETURN);
        }
        REQUIRE_FALSE(engine->dialogue().active());
        REQUIRE(engine->step(3));
    }
    void talk(int options, bool second = false) {
        press(SDL_SCANCODE_E);
        REQUIRE(engine->dialogue().active());
        for (int i = 0; i < 5 && engine->dialogue().view().choices.empty(); ++i)
            press(SDL_SCANCODE_RETURN);
        REQUIRE(engine->dialogue().view().choices.size() == static_cast<std::size_t>(options));
        if (second) press(SDL_SCANCODE_DOWN);
        press(SDL_SCANCODE_RETURN);
        finishTalking();
    }
    void warning(bool area, bool compareFrame) {
        const auto& reg = engine->scene().registry();
        const auto enemies = reg.view<rpg::Enemy>();
        REQUIRE(enemies.size() == 1);
        const auto enemy = *enemies.begin();
        for (int i = 0; i < 26; ++i) {
            const auto* intent = reg.try_get<rpg::AttackIntent>(enemy);
            if (intent && intent->area == area && intent->projectile != area &&
                reg.get<rpg::Abilities>(enemy).phase == rpg::AbilityPhase::Startup) {
                CHECK(intent->target == player());
                REQUIRE(engine->lastHud().boss.has_value());
                if (!compareFrame) return;
                const auto key = std::string(dense ? "chapel_painterly_" : "chapel_classic_") +
                                 (area ? "toll" : "cinder");
                auto result =
                    test::checkGolden(key, engine->lastFrame(), 0, test::defaultGoldenConfig());
                CHECK_MESSAGE(result.passed, result.message);
                return;
            }
            REQUIRE(engine->step(6));
        }
        FAIL("Missing Warden wind-up");
    }
    void capture(const char* name) {
        const auto& image = engine->lastTarget();
        if (!dense && compare) REQUIRE(assets::savePng(image, out / (std::string(name) + ".png")));
        REQUIRE(image.width == (dense ? 960 : 240));
        REQUIRE(image.height == (dense ? 540 : 135));
        if (compare) {
            if (dense) {
                const auto& stats = engine->renderStats();
                if (SDL_getenv("OBSKUR_CHAPEL_TIMING"))
                    std::cout << "Painterly " << name << ": sprites " << stats.sceneSprites
                              << ", particles " << stats.particles << ", quads " << stats.quads
                              << ", terrain " << stats.terrainQuads << '\n';
            }
            auto result = test::checkGolden(
                std::string(dense ? "chapel_painterly_" : "chapel_classic_") + name, image, 0,
                test::defaultGoldenConfig());
            CHECK_MESSAGE(result.passed, result.message);
        }
    }
};

void visitKeeper(Pilgrimage& game, const nlohmann::json& design) {
    auto& e = *game.engine;
    game.plate("entrance.png");
    game.travel("maps/memory.tmj", SDL_SCANCODE_W);
    game.plate("memory.png");
    game.talk(2, true);
    REQUIRE(game.count("keepsake") == 0);
    CHECK_FALSE(e.world().flag("chapel.received"));
    game.talk(2);
    CHECK(game.lines.find(design.at("gift").get<std::string>()) != std::string::npos);
    REQUIRE(e.world().flag("chapel.received"));
    REQUIRE(game.count("keepsake") == 1);
    game.travel("maps/nave.tmj", SDL_SCANCODE_A);
    const auto before = e.atlas().stats();
    game.travel("maps/memory.tmj", SDL_SCANCODE_W);
    game.press(SDL_SCANCODE_E);
    REQUIRE(e.dialogue().active());
    CHECK(e.dialogue().view().name == design.at("keeper").get<std::string>());
    REQUIRE(e.step(120));
    REQUIRE(assets::savePng(e.lastFrame(), game.out / "keeper.png"));
    game.finishTalking();
    CHECK(game.count("keepsake") == 1);
    CHECK_FALSE(e.world().flag("chapel.returned"));
    game.travel("maps/nave.tmj", SDL_SCANCODE_A);
    const auto after = e.atlas().stats();
    MESSAGE("atlas slots ", before.regions, " -> ", after.regions, ", layers ", before.layers,
            " -> ", after.layers);
    CHECK(after.regions == before.regions);
    CHECK(after.layers == before.layers);
}

void chooseRoute(Pilgrimage& game, bool fight, bool shop, const nlohmann::json& design) {
    auto& e = *game.engine;
    auto& flags = e.world();

    game.capture("orchard");
    game.talk(2, true);
    CHECK_FALSE(flags.flag("chapel.page"));
    CHECK(e.quests().state("register") == rpg::QuestState::Inactive);
    game.talk(2);
    REQUIRE(flags.flag("chapel.page"));
    REQUIRE(e.quests().state("register") == rpg::QuestState::Active);
    if (shop) {
        game.press(SDL_SCANCODE_E);
        REQUIRE(e.dialogue().active());
        game.finishTalking();
    }
    REQUIRE(game.count("gold") == 5);
    game.walkTo(164.f);
    game.capture("approach");
    if (game.dense && game.compare && SDL_getenv("OBSKUR_CHAPEL_TIMING"))
        sampleView(e, "Approach held", 0);
    game.travel("maps/nave.tmj");
    if (!design.is_null()) visitKeeper(game, design);
    if (shop) game.trade(true);
    game.walkTo(155.f);
    game.capture("nave");
    CHECK(e.lastHud().questLine.find("Find the Scribe") != std::string::npos);
    game.talk(2, fight);
    CHECK(flags.flag("chapel.mercy") == !fight);
    CHECK(flags.flag("chapel.challenge") == fight);
    REQUIRE(flags.flag("chapel.chosen"));
    game.press(SDL_SCANCODE_E);
    REQUIRE(e.dialogue().active());
    CHECK(e.dialogue().view().choices.empty());
    game.finishTalking();
}

// The uninterrupted runs keep the art review's camera and animation timing.
// In a second pair, buy the ribbon and restart after committing to each promise.
void completeRoutes(bool dense, bool resume = false, const fs::path& trial = {}) {
    nlohmann::json design;
    if (!trial.empty()) design = nlohmann::json::parse(std::ifstream(trial / "design.json"));
    const auto hp = trial.empty() ? 32 : design.at("wardenHp").get<int>();
    for (bool fight : {false, true}) {
        CAPTURE(fight);
        const auto* route = dense ? (fight ? "paint-force" : "paint-peace")
                                  : (fight ? "chapel-force" : "chapel-peace");
        if (resume) route = fight ? "resume-force" : "resume-peace";
        if (!trial.empty()) route = dense ? "trial-paint" : "trial-classic";
        Pilgrimage game(route, 2, dense, trial);
        game.compare = !fight && !resume && trial.empty();
        chooseRoute(game, fight, resume, design);
        if (resume) game.saveAndReopen();
        auto& e = *game.engine;
        auto& flags = e.world();
        auto& reg = e.scene().registry();
        REQUIRE(e.quests().state("register") == rpg::QuestState::Active);
        REQUIRE(flags.flag("chapel.chosen"));
        CHECK(flags.flag("chapel.mercy") == !fight);
        CHECK(flags.flag("chapel.challenge") == fight);
        CHECK(game.count("ribbon") == (resume ? 1 : 0));
        CHECK(game.count("gold") == (resume ? 0 : 5));
        game.travel("maps/crypt.tmj");
        if (!trial.empty()) {
            auto wardens = reg.view<rpg::Enemy>();
            REQUIRE(wardens.size() == 1);
            CHECK(reg.get<rpg::Stats>(*wardens.begin()).block.current("hp") == hp);
        }
        if (resume && fight) game.dieAndContinue();
        game.walkTo(143.f);
        game.capture("crypt");
        CHECK(e.lastHud().questLine.find("End the oath") != std::string::npos);
        REQUIRE_FALSE(flags.flag("chapel.free"));
        game.press(SDL_SCANCODE_E);
        if (fight) {
            CHECK_FALSE(flags.flag("chapel.free"));
            game.warning(true, !resume && trial.empty());
            game.walkTo(166.f);
            for (int i = 0; i < 6 && !flags.flag("chapel.free"); ++i) {
                game.press(SDL_SCANCODE_J);
                REQUIRE(e.step(32));
                if (i == 1) game.warning(false, !resume && trial.empty());
            }
        } else {
            REQUIRE(e.step(4));
            auto wardens = reg.view<rpg::Enemy>();
            REQUIRE(wardens.size() == 1);
            const auto warden = *wardens.begin();
            CHECK_FALSE(reg.get<rpg::Hurtbox>(warden).enabled);
            CHECK(reg.get<rpg::Stats>(warden).block.current("hp") == hp);
        }
        REQUIRE(flags.flag("chapel.free"));
        CHECK_FALSE(flags.flag("chapel.returned"));
        game.travel("maps/cloister.tmj");
        game.capture("cloister");
        CHECK(e.lastHud().questLine.find("Return to Rill") != std::string::npos);
        REQUIRE(flags.flag("chapel.returned"));
        CHECK_FALSE(flags.flag("chapel.delivered"));
        game.travel("maps/orchard.tmj");
        game.talk(1);
        CHECK((game.lines.find("Nell's ribbon") != std::string::npos) == resume);
        CHECK(game.lines.find(fight ? "The Broken Oath" : "The Names Restored") !=
              std::string::npos);
        CHECK(flags.flag("chapel.ribbon") == resume);
        CHECK(game.count("ribbon") == 0);
        if (!trial.empty()) CHECK(game.count("keepsake") == 1);
        CHECK(flags.flag("chapel.names_restored") == !fight);
        CHECK(flags.flag("chapel.oath_broken") == fight);
        CHECK(flags.flag("chapel.delivered"));
        CHECK(flags.flag("game.credits"));
        CHECK(e.quests().state("register") == rpg::QuestState::Completed);
        CHECK(reg.get<rpg::Inventory>(game.player()).count("seal") == 1);
        REQUIRE(e.uiStack().top());
        CHECK(e.uiStack().top()->name() == "credits");
    }
}

TEST_CASE("Silent Chapel: side room production trial") {
    if (const char* trial = SDL_getenv("OBSKUR_CHAPEL_TRIAL")) {
        REQUIRE(*trial);
        completeRoutes(false, false, trial);
        if (SDL_getenv("OBSKUR_CHAPEL_TRIAL_PAINTERLY")) completeRoutes(true, false, trial);
    } else {
        // In the unchanged campaign this same lamp is scenery.
        Pilgrimage game("chapel-before");
        game.travel("maps/nave.tmj");
        game.plate("entrance.png");
        game.press(SDL_SCANCODE_W, 32);
        REQUIRE_FALSE(game.engine->transitioning());
        CHECK(game.engine->tiledMap()->path == "maps/nave.tmj");
    }
}

TEST_CASE("Silent Chapel: carry the page to the crypt and return through the cloister") {
    completeRoutes(false);
}

TEST_CASE("Silent Chapel: Nell's trade and both promises survive a restart and Continue") {
    completeRoutes(false, true);
    if (SDL_getenv("OBSKUR_CHAPEL_RESTART_PAINTERLY")) completeRoutes(true, true);
}

TEST_CASE("Silent Chapel: Painterly shares the route and both outcomes") {
    completeRoutes(true);
}

TEST_CASE("Silent Chapel: Painterly motion, live HUD and orchard texture use") {
    Pilgrimage game("paint-effects", 2, true);
    auto& e = *game.engine;
    REQUIRE(e.reloadHud());
    e.assets().waitAll();
    e.scene().camera().stopFollowing();
    e.camera().position = {-22, 130};
    REQUIRE(e.step(4));
    auto& env = e.scene().environment();
    CHECK(env.fogDensity > 0);
    CHECK(env.rippleAmplitude > 0);
    REQUIRE(e.lastHud().bound.contains("hp"));
    CHECK(e.lastHud().bound.at("hp").fraction.has_value());
    CHECK(e.lastHud().bound.contains("slot3"));
    const auto& reg = e.scene().registry();
    const auto pools = reg.view<scene::ParticlePool>();
    REQUIRE(pools.size() == 1);
    const auto& petals = reg.get<scene::ParticlePool>(*pools.begin());
    REQUIRE(petals.size() > 0);
    const auto z = petals.z.front();
    REQUIRE(e.step(5));
    REQUIRE(petals.size() > 0);
    CHECK(petals.z.front() != z);
    game.compare = true;
    game.capture("pan");
    const auto& memory = gfx::textureMemory();
    const auto atlas = memory.byGroup[static_cast<std::size_t>(gfx::TextureGroup::Atlas)];
    CHECK(atlas > 0);
    CHECK(memory.current > atlas);
    auto hud =
        test::checkGolden("chapel_painterly_hud", e.lastFrame(), 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(hud.passed, hud.message);
    // The moving fringe beyond the orchard bank is below the shared path.
    e.camera().position = {-163, 186};
    REQUIRE(e.step(1));
    game.capture("bank");
    const auto water = e.lastTargetHash();
    REQUIRE(e.step(18));
    CHECK(e.lastTargetHash() != water);
    const auto animated = e.lastTargetHash();
    env.waterGlint = env.waterSky = env.rippleAmplitude = 0;
    REQUIRE(e.step(0));
    CHECK(e.lastTargetHash() != animated);
    // Recreate the central view after all captures, so profiling never changes the references.
    if (SDL_getenv("OBSKUR_CHAPEL_TIMING")) {
        REQUIRE(e.loadEnvironment("evening.json"));
        e.camera().position = {-22, 130};
        sampleView(e, "Orchard in motion", 1);
    }
}

TEST_CASE("Silent Chapel: skipping the courier cannot activate either route") {
    Pilgrimage game("chapel-no-page");
    auto& e = *game.engine;
    auto& flags = e.world();
    game.travel("maps/nave.tmj");
    game.trade(false);
    game.walkTo(155.f);
    game.press(SDL_SCANCODE_E);
    REQUIRE(e.dialogue().active());
    CHECK(e.dialogue().view().choices.empty());
    game.finishTalking();
    CHECK_FALSE(flags.flag("chapel.chosen"));
    game.travel("maps/crypt.tmj");
    game.walkTo(143.f);
    game.press(SDL_SCANCODE_E);
    game.walkTo(166.f);
    game.press(SDL_SCANCODE_J);
    REQUIRE(e.step(60));
    auto& reg = e.scene().registry();
    auto wardens = reg.view<rpg::Enemy>();
    REQUIRE(wardens.size() == 1);
    const auto warden = *wardens.begin();
    CHECK_FALSE(reg.get<rpg::Hurtbox>(warden).enabled);
    CHECK(reg.get<rpg::Stats>(warden).block.current("hp") == 32);
    CHECK_FALSE(flags.flag("chapel.free"));
    CHECK_FALSE(flags.flag("chapel.returned"));
    CHECK_FALSE(flags.flag("game.credits"));
    CHECK(reg.get<rpg::Inventory>(game.player()).count("seal") == 0);
}

TEST_CASE("Silent Chapel: Classic approach scrolls in whole pixel blocks at 1080p") {
    const char* capture = SDL_getenv("OBSKUR_CHAPEL_PAN");
    Pilgrimage game("chapel-pan", 8);
    auto& e = *game.engine;
    e.scene().camera().stopFollowing();
    e.assets().waitAll();
    REQUIRE(e.step(4));
    REQUIRE(e.worldLayout().integerScale == 8);
    REQUIRE(e.worldLayout().exact());
    REQUIRE(e.lastFrame().width == 1920);
    REQUIRE(e.lastFrame().height == 1080);
    if (capture) REQUIRE(fs::create_directories(capture));

    // Compare world depth at corresponding points. Screen-space grading is
    // allowed to change colour, but a rigid scene cannot lose a pixel edge.
    std::vector<float> previous;
    for (int i = 0; i <= 48; ++i) {
        CAPTURE(i);
        const auto x = -34.f + float(i) * .5f;
        e.camera().position = {x, 130};
        REQUIRE(e.step(1));
        REQUIRE(e.lastTarget().width == 240);
        REQUIRE(e.lastTarget().height == 135);
        CHECK(e.cameraView().origin.x == int(std::floor(x + .5f)) - 120);
        const auto& depth = e.lastTargetDepth();
        REQUIRE(depth.size() == 240 * 135);
        if (i) {
            const int shift = i % 2;
            int differences = 0;
            for (int row = 1; row < 134; ++row) {
                for (int col = 1; col < 238; ++col) {
                    const auto at = static_cast<std::size_t>(row * 240 + col);
                    if (std::abs(depth[at] - previous[at + static_cast<std::size_t>(shift)]) >
                        .00001f)
                        ++differences;
                }
            }
            CHECK(differences == 0);
        }
        previous = depth;
        if (i == 24) {
            auto result = test::checkGolden("chapel_classic_pan", e.lastTarget(), 0,
                                            test::defaultGoldenConfig());
            CHECK_MESSAGE(result.passed, result.message);
        }
        if (capture)
            REQUIRE(
                assets::savePng(e.lastFrame(), fs::path(capture) / (std::to_string(i) + ".png")));
    }
}
} // namespace
