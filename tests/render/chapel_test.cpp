#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "support/golden.hpp"

#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace obskur;
namespace fs = std::filesystem;

struct Pilgrimage {
    std::unique_ptr<Engine> engine;
    fs::path out;
    bool compare = false;
    explicit Pilgrimage(const char* route, int scale = 2) {
        const fs::path source(OBSKUR_SOURCE_DIR);
        out = fs::temp_directory_path() / "obskur_render_tests" / route;
        fs::remove_all(out);
        fs::create_directories(out);
        auto desc = playerMain({}, nullptr, (source / "games/chapel").string(),
                               (source / "assets").string());
        desc.window.width = 240 * scale;
        desc.window.height = 135 * scale;
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        engine =
            Engine::create(desc, {.hidden = true, .captureFrames = true, .prefPath = out.string()});
        REQUIRE(engine);
        desc.start(*engine);
        engine->assets().waitAll();
        REQUIRE(engine->step(2));
        REQUIRE(engine->uiStack().top());
        REQUIRE(engine->uiStack().top()->name() == "title");
        press(SDL_SCANCODE_RETURN);
        REQUIRE(engine->step(3));
    }
    void press(SDL_Scancode code, int ticks = 1) {
        auto& keys = engine->inputDevices();
        const auto key = static_cast<std::uint16_t>(code);
        keys.keyDown(key);
        REQUIRE(engine->step(ticks));
        keys.keyUp(key);
        REQUIRE(engine->step(1));
    }
    auto player() const {
        const auto players = engine->players();
        REQUIRE(players.size() == 1);
        return players.front();
    }
    float x() const { return engine->scene().registry().get<scene::Transform>(player()).x; }
    void walkTo(float target) {
        for (int i = 0; i < 32 && x() < target; ++i) press(SDL_SCANCODE_D, 4);
        REQUIRE(x() >= target);
    }
    void east(std::string_view destination) {
        for (int i = 0; i < 9 && !engine->transitioning(); ++i) press(SDL_SCANCODE_D, 10);
        REQUIRE(engine->transitioning());
        engine->assets().waitAll();
        REQUIRE(engine->step(70));
        REQUIRE(engine->tiledMap()->path == destination);
    }
    void finishTalking() {
        for (int i = 0; i < 10 && engine->dialogue().active(); ++i) press(SDL_SCANCODE_RETURN);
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
    void capture(const char* name) {
        const auto& image = engine->lastTarget();
        REQUIRE(assets::savePng(image, out / (std::string(name) + ".png")));
        if (compare) {
            auto result = test::checkGolden(std::string("chapel_classic_") + name, image, 0,
                                            test::defaultGoldenConfig());
            CHECK_MESSAGE(result.passed, result.message);
        }
    }
};

TEST_CASE("Silent Chapel: carry the page to the crypt and return through the cloister") {
    for (bool fight : {false, true}) {
        CAPTURE(fight);
        Pilgrimage game(fight ? "chapel-force" : "chapel-peace");
        game.compare = !fight;
        auto& e = *game.engine;
        auto& flags = e.world();
        auto& reg = e.scene().registry();
        game.capture("orchard");
        game.talk(2, true);
        CHECK_FALSE(flags.flag("chapel.page"));
        CHECK(e.quests().state("register") == rpg::QuestState::Inactive);
        game.talk(2);
        REQUIRE(flags.flag("chapel.page"));
        REQUIRE(e.quests().state("register") == rpg::QuestState::Active);
        game.walkTo(164.f);
        game.capture("approach");
        game.east("maps/nave.tmj");
        game.walkTo(155.f);
        game.capture("nave");
        game.talk(2, fight);
        CHECK(flags.flag("chapel.mercy") == !fight);
        CHECK(flags.flag("chapel.challenge") == fight);
        REQUIRE(flags.flag("chapel.chosen"));
        game.press(SDL_SCANCODE_E);
        REQUIRE(e.dialogue().active());
        CHECK(e.dialogue().view().choices.empty());
        game.finishTalking();
        game.east("maps/crypt.tmj");
        game.walkTo(143.f);
        game.capture("crypt");
        REQUIRE_FALSE(flags.flag("chapel.free"));
        game.press(SDL_SCANCODE_E);
        if (fight) {
            CHECK_FALSE(flags.flag("chapel.free"));
            game.walkTo(166.f);
            for (int i = 0; i < 6 && !flags.flag("chapel.free"); ++i) {
                game.press(SDL_SCANCODE_J);
                REQUIRE(e.step(32));
            }
        } else {
            REQUIRE(e.step(4));
            auto wardens = reg.view<rpg::Enemy>();
            REQUIRE(wardens.size() == 1);
            const auto warden = *wardens.begin();
            CHECK_FALSE(reg.get<rpg::Hurtbox>(warden).enabled);
            CHECK(reg.get<rpg::Stats>(warden).block.current("hp") == 32);
        }
        REQUIRE(flags.flag("chapel.free"));
        CHECK_FALSE(flags.flag("chapel.returned"));
        game.east("maps/cloister.tmj");
        game.capture("cloister");
        REQUIRE(flags.flag("chapel.returned"));
        CHECK_FALSE(flags.flag("chapel.delivered"));
        game.east("maps/orchard.tmj");
        game.talk(1);
        CHECK(flags.flag("chapel.delivered"));
        CHECK(e.quests().state("register") == rpg::QuestState::Completed);
        CHECK(reg.get<rpg::Inventory>(game.player()).count("seal") == 1);
        REQUIRE(e.uiStack().top());
        CHECK(e.uiStack().top()->name() == "credits");
    }
}

TEST_CASE("Silent Chapel: skipping the courier cannot activate either route") {
    Pilgrimage game("chapel-no-page");
    auto& e = *game.engine;
    auto& flags = e.world();
    game.east("maps/nave.tmj");
    game.walkTo(155.f);
    game.press(SDL_SCANCODE_E);
    REQUIRE(e.dialogue().active());
    CHECK(e.dialogue().view().choices.empty());
    game.finishTalking();
    CHECK_FALSE(flags.flag("chapel.chosen"));
    game.east("maps/crypt.tmj");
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
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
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
