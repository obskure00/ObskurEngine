#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"

#include <filesystem>
#include <string_view>

namespace {
using namespace obskur;
namespace fs = std::filesystem;

struct Pilgrimage {
    std::unique_ptr<Engine> engine;
    fs::path out;
    explicit Pilgrimage(const char* route) {
        const fs::path source(OBSKUR_SOURCE_DIR);
        out = fs::temp_directory_path() / "obskur_render_tests" / route;
        fs::remove_all(out);
        fs::create_directories(out);
        auto desc = playerMain({}, nullptr, (source / "games/chapel").string(),
                               (source / "assets").string());
        desc.window.width = 480;
        desc.window.height = 270;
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
    void capture(const char* name) { REQUIRE(assets::savePng(engine->lastTarget(), out / name)); }
};

TEST_CASE("Silent Chapel: carry the page to the crypt and return through the cloister") {
    for (bool fight : {false, true}) {
        CAPTURE(fight);
        Pilgrimage game(fight ? "chapel-force" : "chapel-peace");
        auto& e = *game.engine;
        auto& flags = e.world();
        auto& reg = e.scene().registry();
        game.capture("orchard.png");
        game.talk(2, true);
        CHECK_FALSE(flags.flag("chapel.page"));
        CHECK(e.quests().state("register") == rpg::QuestState::Inactive);
        game.talk(2);
        REQUIRE(flags.flag("chapel.page"));
        REQUIRE(e.quests().state("register") == rpg::QuestState::Active);
        game.walkTo(164.f);
        game.capture("approach.png");
        game.east("maps/nave.tmj");
        game.walkTo(155.f);
        game.capture("nave.png");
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
        game.capture("crypt.png");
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
        game.capture("cloister.png");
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
} // namespace
