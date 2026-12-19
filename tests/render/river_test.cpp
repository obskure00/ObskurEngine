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

#include <glm/geometric.hpp>

#include <cstdint>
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
            reg.get<anim::Animator>(rider).direction = anim::Direction::SE;
            auto& focus = reg.get<fx::RevealFocus>(rider);
            CHECK(focus.enabled);
            focus.enabled = effects;
            auto falls = reg.view<anim::Animator>(entt::exclude<fx::RevealFocus>);
            REQUIRE(falls.begin() != falls.end());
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

TEST_CASE("river route: rider turns with keys and the chapel and trunks block movement") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto desc = playerMain({}, nullptr, (src / "games/river").string(), (src / "assets").string());
    desc.render.resolution = {960, 540};
    desc.render.scaleMode = ScaleMode::IntegerLetterbox;
    desc.window.width = 960;
    desc.window.height = 540;
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
    REQUIRE(engine);
    REQUIRE(desc.start);
    desc.start(*engine);
    engine->assets().waitAll();
    auto& level = engine->scene();
    auto& reg = level.registry();
    REQUIRE(engine->players().size() == 1);
    const auto rider = engine->players().front();
    auto& input = engine->inputDevices();
    std::set<std::pair<int, int>> poses;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            if (!x && !y) continue;
            const auto h = static_cast<std::uint16_t>(x < 0 ? SDL_SCANCODE_A : SDL_SCANCODE_D);
            const auto v = static_cast<std::uint16_t>(y < 0 ? SDL_SCANCODE_W : SDL_SCANCODE_S);
            if (x) input.keyDown(h);
            if (y) input.keyDown(v);
            REQUIRE(engine->step(2));
            const auto& sprite = reg.get<scene::Sprite>(rider);
            REQUIRE(sprite.srcSize == glm::ivec2(42, 37));
            CHECK(sprite.pivot == glm::ivec2(x < 0 ? 21 : 20, 34));
            CHECK(int(sprite.flip) == (x < 0 ? 1 : 0));
            poses.emplace(sprite.srcPos.x, sprite.flip);
            const auto pos = sprite.srcPos;
            if (x) input.keyUp(h);
            if (y) input.keyUp(v);
            REQUIRE(engine->step(1));
            CHECK(sprite.srcPos == pos);
        }
    CHECK(poses.size() == 8);
    int trees = 0;
    int faces = 0;
    for (const auto [e, t, s] : reg.view<scene::Transform, scene::Sprite>().each()) {
        if (s.kind == scene::SpriteKind::SouthFace || s.kind == scene::SpriteKind::EastFace) {
            CHECK(t.x == 218);
            CHECK(t.y == 134);
            CHECK(s.reveal);
            ++faces;
        }
        if (s.sway == 0.f || !s.reveal) continue;
        ++trees;
        const glm::vec2 p{t.x, t.y}, offset{10, 0};
        CHECK(level.physics().castRay(p - offset, p + offset, 28).has_value());
        CHECK_FALSE(level.physics().castRay(p - offset, p + offset, 60));
    }
    CHECK(trees == 5);
    CHECK(faces == 2);
    reg.remove<scene::PlayerControl>(rider);
    auto approach = [&](glm::vec2 centre, glm::vec2 out, float radius, bool round) {
        level.teleport(rider, {centre + out * (radius + 16), 16});
        reg.get<physics::Body>(rider).velocity = -90.f * out;
        REQUIRE(engine->step(20));
        const auto& t = reg.get<scene::Transform>(rider);
        CAPTURE(t.x);
        CAPTURE(t.y);
        // Sliding around the curved trunk changes the normal at contact.
        const auto delta = glm::vec2(t.x, t.y) - centre;
        CHECK(glm::dot(delta, out) > radius);
        const float gap = (round ? glm::length(delta) : glm::dot(delta, out)) - radius;
        CHECK(gap > 4.f);
        CHECK(gap < 6.f);
    };
    for (glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)})
        approach({200, 116}, dir, 18, false);
    approach({174, 191}, {0, -1}, 4, true);

    // Check both wall planes, the complete roof and the reveal from behind.
    level.camera().stopFollowing();
    engine->camera().position = {66, 135};
    reg.get<physics::Body>(rider).velocity = {0, 0};
    reg.get<anim::Animator>(rider).direction = anim::Direction::E;
    REQUIRE(engine->loadEnvironment("environments/river-daylight.json"));
    assets::Image plate(240, 405);
    int row = 0;
    for (glm::vec3 foot :
         {glm::vec3(200, 146, 16), glm::vec3(230, 116, 16), glm::vec3(188, 86, 16)}) {
        level.teleport(rider, foot);
        REQUIRE(engine->step(2));
        int checked = 0;
        for (const auto& entry : engine->pickEntries()) {
            const auto part = static_cast<entt::entity>(entry.entity);
            const auto* sprite = reg.try_get<scene::Sprite>(part);
            if (!sprite || (sprite->kind != scene::SpriteKind::SouthFace &&
                            sprite->kind != scene::SpriteKind::EastFace))
                continue;
            ++checked;
            CHECK(((entry.quad.flags & render::kFlagReveal) != 0) ==
                  (foot.x < 218 && foot.y < 134));
        }
        CHECK(checked == 2);
        const auto& frame = engine->lastTarget();
        REQUIRE(frame.width == 240);
        REQUIRE(frame.height == 135);
        for (int y = 0; y < 135; ++y)
            for (int x = 0; x < 240; ++x) plate.set(x, row + y, frame.at(x, y));
        row += 135;
    }
    const auto golden = test::checkGolden("river_chapel", plate, 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
} // namespace
