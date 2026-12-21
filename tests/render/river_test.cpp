// The same 80 fixed ticks through the canopy, with and without the river effects.
#include "app/checkpoint.hpp"
#include "app/engine_mounts.hpp"
#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/composition.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"
#include "support/golden.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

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
            // Keep the lighting baselines on the original five-view knight.
            const auto oldHorse = engine->assets().loadNow<anim::SpriteSheet>("sprites/rider.json");
            const auto oldRider =
                engine->assets().loadNow<anim::SpriteSheet>("sprites/knight.json");
            REQUIRE(oldHorse.ready());
            REQUIRE(oldRider.ready());
            reg.get<anim::Animator>(rider).sheet = oldHorse.id();
            reg.get<anim::Saddle>(rider).rider = oldRider.id();
            reg.remove<scene::PlayerControl>(rider);
            reg.get<anim::Animator>(rider).direction = anim::Direction::SE;
            auto& focus = reg.get<fx::RevealFocus>(rider);
            CHECK(focus.enabled);
            focus.enabled = effects;
            auto falls = reg.view<anim::Animator>(entt::exclude<fx::RevealFocus, HorseVisual>);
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

TEST_CASE("mount: cross a region, park, walk, restore, return, remount and summon") {
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "personal-mount";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(src / "games/river", root, fs::copy_options::recursive);
    auto map = Json::parse(std::ifstream(root / "maps/river.tmj"));
    map["layers"][0]["data"] = std::vector<int>(400, 1);
    auto& objects = map["layers"][1]["objects"];
    objects = Json::array({objects[0]});
    map["layers"][2]["objects"] = Json::array();
    std::ofstream(root / "maps/road.tmj") << map;
    std::ofstream(root / "maps/field.tmj") << map;
    for (const auto* flag : {"indoor", "noRiding"}) {
        auto interior = map;
        interior["properties"].push_back({{"name", flag}, {"type", "bool"}, {"value", true}});
        std::ofstream(root / "maps" / (std::string(flag) + ".tmj")) << interior;
    }
    auto desc = playerMain({}, nullptr, root.string(), (src / "assets").string());
    auto engine = Engine::create(desc, {.hidden = true});
    REQUIRE(engine);
    desc.start(*engine);
    auto& level = engine->scene();
    auto& reg = level.registry();
    auto& keys = engine->inputDevices();
    const auto settle = [&] {
        engine->assets().waitAll();
        REQUIRE(engine->step(2));
        REQUIRE(engine->players().size() == 1);
        REQUIRE(reg.view<HorseVisual>().size() == 1);
        return engine->players().front();
    };
    auto rider = settle();
    const auto go = [&](const char* path) { return engine->travel(path, "start", std::nullopt); };
    const auto press = [&](SDL_Scancode scancode, int ticks = 1) {
        const auto key = static_cast<std::uint16_t>(scancode);
        keys.keyDown(key);
        REQUIRE(engine->step(ticks));
        keys.keyUp(key);
        REQUIRE(engine->step(2));
    };
    REQUIRE(map["layers"][1]["objects"][0]["name"] == "start");
    REQUIRE(go("maps/road.tmj"));
    REQUIRE(engine->step(2));
    CHECK_FALSE(go("maps/indoor.tmj"));
    CHECK_FALSE(go("maps/noRiding.tmj"));
    CHECK(engine->tiledMap()->path == "maps/road.tmj");
    auto mountedSave = Json::parse(engine->saveData());
    mountedSave["map"] = "maps/noRiding.tmj";
    REQUIRE_FALSE(engine->restoreData(mountedSave.dump()));
    CHECK(engine->tiledMap()->path == "maps/road.tmj");
    auto pos = [&] {
        const auto& t = reg.get<scene::Transform>(rider);
        return glm::vec3(t.x, t.y, t.z);
    };
    const auto origin = pos();
    const auto wall = [&](float x, float bottom) {
        const world::WallSegment beam{{x, origin.y - 80}, {x, origin.y + 80}, bottom, 40.f, false};
        level.physics().setStaticSegments(894, {&beam, 1});
    };
    // The arch is high enough on foot but stops the mounted body.
    wall(origin.x + 16, 24);
    press(SDL_SCANCODE_D, 26);
    CHECK(pos().x > origin.x + 5);
    CHECK(pos().x < origin.x + 13);
    level.teleport(rider, origin);
    REQUIRE(engine->step(2));
    press(SDL_SCANCODE_E);
    REQUIRE(reg.get<anim::Saddle>(rider).transitioning);
    CHECK_FALSE(go("maps/field.tmj"));
    const auto landing = reg.get<anim::Saddle>(rider).release;
    const auto obstacle = level.spawn(landing);
    reg.emplace<physics::Body>(obstacle, physics::Body{.radius = 1, .dynamic = false});
    REQUIRE(engine->step(21));
    CHECK(reg.get<anim::Saddle>(rider).blocked);
    CHECK(reg.get<anim::Saddle>(rider).mounted);
    reg.destroy(obstacle);
    press(SDL_SCANCODE_E);
    REQUIRE(engine->step(21));
    REQUIRE(anim::onFoot(reg, rider));
    const auto start = pos();
    press(SDL_SCANCODE_D, 56);
    CHECK(pos().x > origin.x + 18);
    const auto walk = pos();
    auto horse = [&] { return *reg.view<HorseVisual>().begin(); };
    auto parked = [&] {
        REQUIRE(reg.view<HorseVisual>().size() == 1);
        const auto& t = reg.get<scene::Transform>(horse());
        CHECK(glm::vec3(t.x, t.y, t.z) == origin);
        CHECK(reg.get<scene::Sprite>(horse()).visible);
        CHECK(reg.get<anim::PersonalMount>(rider).id == "millrace");
    };
    parked();
    press(SDL_SCANCODE_E);
    CHECK(reg.get<anim::Saddle>(rider).blocked);
    const auto save = engine->saveData();
    auto bad = Json::parse(save);
    const auto clone = bad["party"][0];
    bad["party"].push_back(clone);
    REQUIRE_FALSE(engine->restoreData(bad.dump()));
    CHECK(pos() == walk);
    bad = Json::parse(save);
    auto invalid = Json::parse(bad["party"][0]["prefab"].get<std::string>());
    auto reject = [&](const char* part, const char* field, const char* value) {
        CAPTURE(value);
        auto copy = invalid;
        copy["components"][part][field] = value;
        bad["party"][0]["prefab"] = copy.dump();
        REQUIRE_FALSE(engine->restoreData(bad.dump()));
        parked();
    };
    reject("PersonalMount", "parkedMap", "maps/removed.tmj");
    reject("PersonalMount", "horse", "sprites/gone.json");
    reject("PlayerControl", "strideClip", "unknown");
    reject("Saddle", "rider", "sprites/sedge.json");
    REQUIRE(go("maps/indoor.tmj"));
    press(SDL_SCANCODE_2);
    CHECK(reg.get<anim::Saddle>(rider).blocked);
    CHECK_FALSE(reg.get<scene::Sprite>(horse()).visible);
    CHECK(reg.get<anim::PersonalMount>(rider).parkedMap == "maps/road.tmj");
    REQUIRE(go("maps/road.tmj"));
    parked();
    REQUIRE(engine->restoreData(save));
    rider = settle();
    CHECK(pos() == walk);
    parked();
    press(SDL_SCANCODE_A, 56);
    CHECK(glm::distance(pos(), start) < 2.f);
    wall(origin.x, 24.f);
    press(SDL_SCANCODE_E);
    CHECK(reg.get<anim::Saddle>(rider).blocked);
    CHECK(anim::onFoot(reg, rider));
    level.physics().setStaticSegments(894, {});
    press(SDL_SCANCODE_E);
    REQUIRE(engine->step(21));
    REQUIRE(reg.get<anim::Saddle>(rider).mounted);
    CHECK(pos() == origin);
    CHECK_FALSE(reg.get<scene::Sprite>(horse()).visible);
    REQUIRE(go("maps/field.tmj"));
    REQUIRE(engine->step(2));
    press(SDL_SCANCODE_E);
    REQUIRE(engine->step(21));
    REQUIRE(anim::onFoot(reg, rider));
    REQUIRE(go("maps/road.tmj"));
    std::vector<entt::entity> fences;
    for (float x : {-10.f, 10.f})
        for (float y : {-10.f, 10.f}) {
            const auto fence = level.spawn(pos() + glm::vec3(x, y, 0.f));
            reg.emplace<physics::Body>(fence, physics::Body{.radius = 2, .dynamic = false});
            fences.push_back(fence);
        }
    press(SDL_SCANCODE_2);
    CHECK(reg.get<anim::Saddle>(rider).blocked);
    CHECK(reg.get<anim::PersonalMount>(rider).parkedMap == "maps/field.tmj");
    for (auto e : fences) reg.destroy(e);
    press(SDL_SCANCODE_2);
    CHECK_FALSE(reg.get<anim::Saddle>(rider).blocked);
    CHECK(reg.get<anim::PersonalMount>(rider).parkedMap == "maps/road.tmj");
    REQUIRE(reg.get<scene::Sprite>(horse()).visible);
    REQUIRE(go("maps/field.tmj"));
    CHECK_FALSE(reg.get<scene::Sprite>(horse()).visible);
    REQUIRE(go("maps/road.tmj"));
    press(SDL_SCANCODE_E);
    REQUIRE(engine->step(21));
    CHECK(reg.get<anim::Saddle>(rider).mounted);
    CHECK(reg.get<anim::PersonalMount>(rider).id == "millrace");
    CHECK(reg.view<HorseVisual>().size() == 1);
}

TEST_CASE("saddle: river ride, dismount, remount and save restoration") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto desc = playerMain({}, nullptr, (src / "games/river").string(), (src / "assets").string());
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
    REQUIRE(engine);
    REQUIRE(desc.start);
    desc.start(*engine);
    auto& assets = engine->assets();
    auto& reg = engine->scene().registry();
    const auto settle = [&] {
        assets.waitAll();
        REQUIRE(engine->step(2));
        REQUIRE(engine->players().size() == 1);
        const auto actor = engine->players().front();
        REQUIRE(reg.all_of<anim::Animator, anim::Saddle, anim::PersonalMount>(actor));
        CHECK(reg.get<anim::PersonalMount>(actor).id == "millrace");
        REQUIRE(reg.view<HorseVisual>().size() == 1);
        const auto horse = *reg.view<HorseVisual>().begin();
        CHECK(reg.get<HorseVisual>(horse).owner == actor);
        CHECK(reg.get<scene::Sprite>(horse).visible == anim::onFoot(reg, actor));
        if (anim::onFoot(reg, actor)) {
            if (auto* l = reg.try_get<scene::SpriteLayers>(actor)) CHECK_FALSE(l->find("saddle"));
            return actor;
        }
        REQUIRE(reg.all_of<scene::SpriteLayers>(actor));
        const auto& layers = reg.get<scene::SpriteLayers>(actor);
        REQUIRE(layers.find("saddle"));
        CHECK(layers.find("saddle")->image == reg.get<anim::Saddle>(actor).rider);
        return actor;
    };
    auto rider = settle();
    const auto& a = reg.get<anim::Animator>(rider);
    // Keep the M21 alignment plate on its original assets. The gameplay
    // checks below run the authored Sedge prefab and its eight drawn views.
    const auto oldHorse = assets.loadNow<anim::SpriteSheet>("sprites/rider.json");
    const auto oldRider = assets.loadNow<anim::SpriteSheet>("sprites/knight.json");
    REQUIRE(oldHorse.ready());
    REQUIRE(oldRider.ready());
    const auto& mount = *oldHorse;
    auto layers = reg.get<scene::SpriteLayers>(rider);
    layers.set({.name = "saddle", .path = {}, .image = oldRider.id()});
    assets::Image plate(8 * 80, 8 * 46, {28, 23, 41, 255});
    for (int col = 0; col < 8; ++col) {
        const auto dir = static_cast<anim::Direction>(col);
        int row = 0;
        for (auto tag : {"ride", "dismount", "beside"}) {
            const auto ref = mount.findClip(tag, dir);
            REQUIRE(ref.clip >= 0);
            for (const auto f : mount.clips[static_cast<std::size_t>(ref.clip)].sequence) {
                const auto doll =
                    anim::paperDoll(assets, mount, f, dir,
                                    scene::Sprite{.flip = static_cast<std::uint8_t>(ref.flip)},
                                    layers, engine->scene().palette());
                REQUIRE(doll.warnings.empty());
                REQUIRE(doll.order.size() == 2);
                for (int y = 0; y < doll.image.height; ++y)
                    for (int x = 0; x < doll.image.width; ++x) {
                        auto pixel = doll.image.at(x, y);
                        if (assets::isOpaque(pixel))
                            plate.set(col * 80 + 40 + x - doll.pivot.x,
                                      row * 46 + 37 + y - doll.pivot.y, pixel);
                    }
                ++row;
            }
        }
        REQUIRE(row == 8);
    }
    const auto golden = test::checkGolden("saddle", plate, 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    const auto interact = [&]() {
        auto& keys = engine->inputDevices();
        keys.keyDown(SDL_SCANCODE_E);
        REQUIRE(engine->step(1));
        keys.keyUp(SDL_SCANCODE_E);
        REQUIRE(engine->step(4));
        REQUIRE(reg.get<anim::Saddle>(rider).transitioning);
    };
    interact();
    CHECK(a.clip == "dismount");
    const auto mid = engine->saveData();
#if OBSKUR_EDITOR
    const auto rewind = checkpoint(*engine);
    REQUIRE(rewind);
    REQUIRE(engine->step(20));
    CHECK_FALSE(reg.get<anim::Saddle>(rider).mounted);
    REQUIRE(rewind());
    CHECK(reg.get<anim::Saddle>(rider).transitioning);
#endif
    REQUIRE(engine->step(20));
    CHECK_FALSE(reg.get<anim::Saddle>(rider).mounted);
    const auto down = engine->saveData();
    REQUIRE(engine->restoreData(mid));
    rider = settle();
    CHECK(reg.get<anim::Saddle>(rider).mounted);
    CHECK(reg.get<anim::Animator>(rider).clip == "ride");
    REQUIRE(engine->restoreData(down));
    rider = settle();
    CHECK_FALSE(reg.get<anim::Saddle>(rider).mounted);
    CHECK(reg.get<anim::Animator>(rider).clip == "run");
    CHECK(reg.get<physics::Body>(rider).height == 22.f);
    const auto start = reg.get<scene::Transform>(rider);
    engine->inputDevices().keyDown(SDL_SCANCODE_A);
    REQUIRE(engine->step(5));
    engine->inputDevices().keyUp(SDL_SCANCODE_A);
    REQUIRE(engine->step(1));
    CHECK(reg.get<scene::Transform>(rider).x < start.x - 1);
    CHECK(reg.get<anim::Animator>(rider).position == 0);
    engine->scene().teleport(rider, {start.x, start.y, start.z});
    interact();
    const auto returning = engine->saveData();
    REQUIRE(engine->step(20));
    CHECK(reg.get<physics::Body>(rider).height == 26.f);
    REQUIRE(engine->restoreData(returning));
    rider = settle();
    CHECK(reg.get<anim::Saddle>(rider).mounted);
    CHECK(reg.get<anim::Animator>(rider).clip == "ride");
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
            CHECK(int(sprite.flip) == 0); // explicit west-facing art keeps the same spear hand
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
