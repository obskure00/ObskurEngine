// The same 80 fixed ticks through the canopy, with and without the river effects.
#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "sim/anim/animator.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "support/golden.hpp"

#include <array>
#include <filesystem>
#include <set>
#include <string>

namespace {
using namespace obskur;
TEST_CASE("river route: four lighting and effects combinations preserve the rider's path") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    for (bool noon : {true, false})
        for (bool effects : {false, true}) {
            CAPTURE(noon);
            CAPTURE(effects);
            auto desc =
                playerMain({}, nullptr, (src / "games/river").string(), (src / "assets").string());
            desc.render.resolution = {960, 540};
            desc.render.scaleMode = ScaleMode::IntegerLetterbox;
            desc.window.width = 960;
            desc.window.height = 540;
            auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
            REQUIRE(engine);
            REQUIRE(desc.start);
            desc.start(*engine);
            engine->assets().waitAll();
            REQUIRE(engine->loadEnvironment(noon ? "environments/river-daylight.json"
                                                 : "environments/river-orchard-dusk.json"));
            auto& level = engine->scene();
            level.camera().stopFollowing();
            engine->camera().position = {-4, 147};
            auto& reg = level.registry();
            REQUIRE(engine->players().size() == 1);
            const auto rider = engine->players().front();
            REQUIRE(reg.all_of<scene::PlayerControl, physics::Body, fx::RevealFocus>(rider));
            reg.remove<scene::PlayerControl>(rider);
            auto& focus = reg.get<fx::RevealFocus>(rider);
            CHECK(focus.enabled);
            focus.enabled = effects;
            auto falls = reg.view<anim::Animator>();
            REQUIRE(falls.size() == 1);
            auto& flow = falls.get<anim::Animator>(falls.front());
            flow.playing = effects;
            int crowns = 0;
            for (auto [e, s] : reg.view<scene::Sprite>().each()) {
                if (s.reveal && s.sway > 0 && s.reflect) ++crowns;
                if (!effects) {
                    s.sway = 0;
                    s.reflect = false;
                }
            }
            CHECK(crowns == 5);
            auto& env = level.environment();
            CHECK(env.timeOfDay == (noon ? 12 : 19));
            if (!effects) {
                env.bloomIntensity = env.waterGlint = env.waterSky = env.rippleAmplitude =
                    env.fogDensity = 0;
                for (auto [e, light] : reg.view<scene::Light>().each()) light.enabled = false;
            }
            assets::Image plate(240, 405);
            std::set<int> phases;
            for (int i = 0; i <= 80; ++i) {
                reg.get<physics::Body>(rider).velocity = {i == 0 ? 0.f : 60.f, 0};
                REQUIRE(engine->step(1));
                const auto& t = reg.get<scene::Transform>(rider);
                CHECK(t.x == doctest::Approx(120.f + float(i)));
                CHECK(t.y == doctest::Approx(168));
                CHECK(t.z == 16);
                phases.insert(flow.position);
                if (i % 40) continue;
                const auto& stats = engine->renderStats();
                CHECK((stats.reflectionQuads > 0) == effects);
                CHECK((stats.lights > 0) == effects);
                const auto& frame = engine->lastTarget();
                REQUIRE(frame.width == 240);
                REQUIRE(frame.height == 135);
                for (int y = 0; y < 135; ++y)
                    for (int x = 0; x < 240; ++x) plate.set(x, y + 135 * (i / 40), frame.at(x, y));
            }
            CHECK(phases.size() == (effects ? 6u : 1u));
            auto key =
                std::string("river_") + (noon ? "noon" : "dusk") + (effects ? "_on" : "_off");
            const auto golden = test::checkGolden(key, plate, 0, test::defaultGoldenConfig());
            CHECK_MESSAGE(golden.passed, golden.message);
        }
}
} // namespace
