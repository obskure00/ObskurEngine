#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"

#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/anim/animator.hpp"
#include "sim/input/recording.hpp"
#include <glm/geometric.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace {
using namespace obskur;
const std::filesystem::path source(OBSKUR_SOURCE_DIR);

std::unique_ptr<Engine> training(glm::ivec2 window = {320, 180}) {
    auto engine = test::makeRenderEngine(test::RenderEngineDesc{
        .window = window, .resolution = {320, 180}, .scaleMode = ScaleMode::IntegerLetterbox});
    auto& vfs = engine->assets().vfs();
    REQUIRE(vfs.mount(source / "assets"));
    REQUIRE(vfs.mount(source / "games/belfry"));
    const auto text = vfs.readText("game.json");
    REQUIRE(text);
    const auto manifest = parseManifest(*text);
    REQUIRE(manifest);
    REQUIRE(manifest->training);
    REQUIRE(startProject(*engine, *manifest));
    engine->assets().waitAll();
    return engine;
}

void press(Engine& e, SDL_Scancode key, int steps = 1) {
    e.inputDevices().keyDown(static_cast<std::uint16_t>(key));
    REQUIRE(e.step(steps));
    e.inputDevices().keyUp(static_cast<std::uint16_t>(key));
    REQUIRE(e.step(1));
}

void fresh(Engine& e) {
    auto& reg = e.scene().registry();
    REQUIRE(e.uiStack().empty());
    REQUIRE(e.players().size() == 1);
    const auto hero = e.players().front();
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 24);
    CHECK(reg.get<rpg::Abilities>(hero).cooldowns.empty());
    CHECK_FALSE(reg.any_of<rpg::Dead, rpg::Hitstop>(hero));
    CHECK(reg.view<rpg::Projectile>().empty());
    CHECK_FALSE(e.world().flag("game.credits"));
    auto bosses = reg.view<rpg::Boss>();
    REQUIRE(bosses.size() == 1);
    auto boss = *bosses.begin();
    CHECK(reg.get<rpg::Boss>(boss).phase == 0);
    CHECK(reg.get<rpg::Stats>(boss).block.current("hp") == 64);
    CHECK(reg.get<rpg::Brain>(boss).def == "watch");
}

TEST_CASE("Ashbell can use device-resolution HUD art over an unchanged combat frame") {
    auto e = training({960, 540});
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    fresh(*e);
    e->setMinimap({.enabled = true});
    REQUIRE(e->step(1));
    REQUIRE(e->lastMinimap().drawn);
    const auto world = e->lastTargetHash();
    const auto camera = e->cameraView();
    const auto health = e->lastUi().at(6, 6);
    REQUIRE(health == glm::u8vec4{214, 64, 72, 255});
    auto options = e->settings();
    options.uiScale = 1;
    options.uiSafeInset = 12;
    e->setSettings(options);
    assets::Image detail(2, 1, {250, 12, 42, 255});
    detail.set(1, 0, {30, 210, 230, 255});
    e->ui().icon(e->uiTexture(detail), {0, 0, 2, 1}, {90, 90});
    REQUIRE(e->step(0));
    CHECK(e->lastTargetHash() == world);
    CHECK(e->cameraView() == camera);
    CHECK(e->lastUi().at(18, 18) == health);
    REQUIRE(!e->lastHud().abilityBoxes.empty());
    const auto box = e->lastHud().abilityBoxes.back();
    CHECK(box.right() == 960 - 16);
    CHECK(box.bottom() == 540 - 16);
    REQUIRE(e->lastMinimap().drawn);
    CHECK(e->lastMinimap().rect.right() == 960 - 16);
    CHECK(e->lastMinimap().rect.pos.y == 16);
    CHECK(e->lastFrame().at(90, 90) == detail.at(0, 0));
    CHECK(e->lastFrame().at(91, 90) == detail.at(1, 0));
}

TEST_CASE("Ashbell training resets from a live shot, a defeat and another attempt") {
    auto e = training();
    REQUIRE(e->step(2));
    REQUIRE(e->uiStack().top());
    CHECK_FALSE(e->uiStack().top()->root().find("load"));
    press(*e, SDL_SCANCODE_RETURN);
    fresh(*e);
    auto& reg = e->scene().registry();
    press(*e, SDL_SCANCODE_R, 14);
    REQUIRE_FALSE(reg.view<rpg::Projectile>().empty());
    press(*e, SDL_SCANCODE_ESCAPE);
    auto* pause = e->uiStack().top();
    REQUIRE(pause);
    CHECK_FALSE(pause->root().find("save"));
    CHECK_FALSE(pause->root().find("load"));
    press(*e, SDL_SCANCODE_DOWN);
    REQUIRE(pause->focus());
    REQUIRE(pause->focus()->id() == "retry");
    press(*e, SDL_SCANCODE_RETURN);
    fresh(*e);
    for (int i = 0; i < 2; ++i) {
        REQUIRE(e->step(285));
        REQUIRE(e->uiStack().top());
        REQUIRE(e->uiStack().top()->name() == "game_over");
        REQUIRE(e->uiStack().top()->focus());
        CHECK(e->uiStack().top()->focus()->id() == "retry");
        CHECK(reg.get<rpg::Stats>(e->players().front()).block.current("hp") == 0);
        press(*e, SDL_SCANCODE_RETURN);
        fresh(*e);
    }
}

TEST_CASE("Ashbell stride holds at rest, yields to actions and follows the attack direction") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    auto& pose = reg.get<anim::Animator>(hero);
    REQUIRE(e->step(8));
    CHECK_FALSE(pose.playing);
    CHECK(pose.position == 0);
    e->inputDevices().keyDown(SDL_SCANCODE_W);
    REQUIRE(e->step(8));
    CHECK(pose.playing);
    CHECK(pose.direction == anim::Direction::N);
    CHECK(pose.position > 0);
    e->inputDevices().keyUp(SDL_SCANCODE_W);
    press(*e, SDL_SCANCODE_J, 8);
    CHECK(pose.clip == "attack");
    CHECK(pose.playing);
    const int frame = pose.position;
    press(*e, SDL_SCANCODE_A);
    CHECK(pose.clip == "attack");
    CHECK(pose.direction == anim::Direction::W);
    CHECK(pose.position >= frame);
    REQUIRE(e->step(24));
    CHECK(pose.clip == "run");
    CHECK_FALSE(pose.playing);
    CHECK(pose.position == 0);
    CHECK(reg.get<rpg::Stats>(*reg.view<rpg::Boss>().begin()).block.current("hp") == 64);
}

TEST_CASE("Ashbell keeps its opening warning when a hostile bolt crosses its line of sight") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    const auto boss = *reg.view<rpg::Boss>().begin();
    press(*e, SDL_SCANCODE_R, 16);
    REQUIRE_FALSE(reg.view<rpg::Projectile>().empty());
    REQUIRE(reg.all_of<rpg::AttackIntent>(boss));
    CHECK(reg.get<rpg::AttackIntent>(boss).target == hero);
    REQUIRE(e->step(45));
    CHECK(reg.get<rpg::Stats>(boss).block.current("hp") == 58);
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 16);
}

TEST_CASE("Ashbell dodge moves once, protects on contact and releases movement and guard") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    auto& action = reg.get<rpg::Abilities>(hero);
    const auto xy = [&] {
        const auto& t = reg.get<scene::Transform>(hero);
        return glm::vec2{t.x, t.y};
    };
    REQUIRE(e->step(44));
    const auto origin = xy();
    glm::vec2 direction;
    SUBCASE("K without movement goes forward while facing east") {
        direction = {1, -1};
        press(*e, SDL_SCANCODE_K);
        CHECK(reg.get<rpg::PlayerController>(hero).facing == scene::Facing::East);
    }
    SUBCASE("Shift follows the new facing and takes precedence over attack") {
        direction = {-1, -1};
        e->inputDevices().keyDown(SDL_SCANCODE_W);
        e->inputDevices().keyDown(SDL_SCANCODE_J);
        press(*e, SDL_SCANCODE_LSHIFT);
        e->inputDevices().keyUp(SDL_SCANCODE_W);
        e->inputDevices().keyUp(SDL_SCANCODE_J);
    }
    REQUIRE(action.current == "dodge");
    REQUIRE(reg.all_of<rpg::DefenseWindow, rpg::Knockback>(hero));
    REQUIRE(e->step(7)); // nine protected ticks including press and release
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 24);
    CHECK(reg.all_of<rpg::DefenseWindow>(hero));
    REQUIRE(e->step(1));
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(hero));
    const auto moved = xy() - origin;
    CHECK(glm::dot(moved, glm::normalize(direction)) == doctest::Approx(22.5f).epsilon(.001));
    CHECK_FALSE(reg.all_of<rpg::Knockback>(hero));
    REQUIRE(e->step(18));
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(hero));
    CHECK(action.phase == rpg::AbilityPhase::Idle);
    CHECK_FALSE(action.dashDirection);
    const auto stopped = xy();
    press(*e, SDL_SCANCODE_K);
    CHECK(action.phase == rpg::AbilityPhase::Idle);
    CHECK(xy() == stopped);
    press(*e, SDL_SCANCODE_D, 4);
    CHECK(xy().x > stopped.x);
}

TEST_CASE("Ashbell dodges on the first tick of an interruption in the visible direction") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    REQUIRE(e->step(2));
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    const auto boss = *reg.view<rpg::Boss>().begin();
    auto& action = reg.get<rpg::Abilities>(hero);
    const auto& t = reg.get<scene::Transform>(hero);
    auto& input = e->inputDevices();
    glm::vec2 direction;
    bool released = false;
    SUBCASE("thrust startup") {
        press(*e, SDL_SCANCODE_J);
        direction = {1, -1};
    }
    SUBCASE("diagonal aim during strafe overrides the movement axis") {
        input.mouseMove(render::worldToWindow(e->worldLayout(), e->cameraView(),
                                              {t.x - 42, t.y - 16, t.z + 9}) -
                        .5f);
        press(*e, SDL_SCANCODE_R);
        input.keyDown(SDL_SCANCODE_D);
        REQUIRE(e->step(1));
        REQUIRE(reg.get<anim::Animator>(hero).direction == anim::Direction::NW);
        direction = {-3, -1};
    }
    SUBCASE("an already released shot stays in flight") {
        press(*e, SDL_SCANCODE_R, 12);
        released = true;
        direction = {1, -1};
    }
    REQUIRE(action.phase == (released ? rpg::AbilityPhase::Active : rpg::AbilityPhase::Startup));
    const auto attack = action.current;
    const auto before = glm::vec2{t.x, t.y};
    input.keyDown(SDL_SCANCODE_K);
    REQUIRE(e->step(1));
    REQUIRE(action.current == "dodge");
    CHECK(action.cooldowns.contains(attack));
    CHECK(reg.all_of<rpg::DefenseWindow>(hero));
    const auto moved = glm::vec2{t.x, t.y} - before;
    CHECK(glm::dot(moved, glm::normalize(direction)) == doctest::Approx(2.5f).epsilon(.001));
    CHECK(reg.view<rpg::Projectile>().size() == (released ? 1u : 0u));
    input.keyUp(SDL_SCANCODE_K);
    input.keyUp(SDL_SCANCODE_D);
    REQUIRE(e->step(20));
    CHECK(reg.view<rpg::Projectile>().empty());
    CHECK(reg.get<rpg::Stats>(boss).block.current("hp") == (released ? 58 : 64));
}

TEST_CASE("Ashbell immunity covers first and last dodge ticks but excludes the next contact") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& scene = e->scene();
    auto& reg = scene.registry();
    const auto hero = e->players().front();
    const auto boss = *reg.view<rpg::Boss>().begin();
    int tick = 0;
    scene.systems().add(scene::Phase::Combat, "contact", [&](scene::SystemContext& ctx) {
        ++tick;
        if (tick != 1 && tick != 9 && tick != 10) return;
        rpg::Hit hit;
        hit.attacker = boss;
        hit.target = hero;
        ctx.events.enqueue(hit);
    });
    e->inputDevices().keyDown(SDL_SCANCODE_K);
    REQUIRE(e->step(10));
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 24);
    REQUIRE(e->step(1));
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 16);
    scene.systems().remove("contact");
}

TEST_CASE("Ashbell resolves an earlier hit without swallowing the next dodge") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& scene = e->scene();
    auto& reg = scene.registry();
    const auto hero = e->players().front();
    rpg::Hit hit;
    hit.attacker = *reg.view<rpg::Boss>().begin();
    hit.target = hero;
    scene.events().trigger(hit);
    const auto& t = reg.get<scene::Transform>(hero);
    const auto before = glm::vec2{t.x, t.y};
    e->inputDevices().keyDown(SDL_SCANCODE_K);
    REQUIRE(e->step(1));
    CHECK(reg.get<rpg::Stats>(hero).block.current("hp") == 16);
    CHECK(reg.all_of<rpg::DefenseWindow>(hero));
    CHECK(glm::length(glm::vec2{t.x, t.y} - before) == doctest::Approx(2.5f).epsilon(.001));
}

TEST_CASE("Ashbell accepts a dodge in recovery and the guardian blocks its travel") {
    auto e = training();
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    auto& reg = e->scene().registry();
    auto hero = e->players().front();
    const auto boss = *reg.view<rpg::Boss>().begin();
    auto& action = reg.get<rpg::Abilities>(hero);
    press(*e, SDL_SCANCODE_D, 15);
    press(*e, SDL_SCANCODE_R, 18);
    REQUIRE(action.phase == rpg::AbilityPhase::Recovery);
    e->inputDevices().keyDown(SDL_SCANCODE_D);
    press(*e, SDL_SCANCODE_K);
    e->inputDevices().keyUp(SDL_SCANCODE_D);
    REQUIRE(action.current == "dodge");
    REQUIRE(e->step(12));
    auto& t = reg.get<scene::Transform>(hero);
    const auto& b = reg.get<scene::Transform>(boss);
    CHECK(t.x < b.x);
    CHECK(glm::length(glm::vec2{b.x - t.x, b.y - t.y}) >= 9.8f);
}

TEST_CASE("Ashbell targets the cursor at bolt height and holds its point while strafing") {
    auto e = training({700, 400});
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    REQUIRE(e->step(4));
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    const auto& action = reg.get<rpg::Abilities>(hero);
    const auto& t = reg.get<scene::Transform>(hero);
    const glm::vec3 point{t.x - 42, t.y - 16, t.z + 9};
    const auto pixel = render::worldToWindow(e->worldLayout(), e->cameraView(), point);
    auto& input = e->inputDevices();
    input.mouseMove(pixel - .5f);
    e->startRecording();
    press(*e, SDL_SCANCODE_R);
    auto record = e->stopRecording();
    REQUIRE(record.frame(0).cursorGround);
    REQUIRE(action.aim);
    CHECK(glm::length(*action.aim - point) < .001f);
    input.mouseMove({360, 270});
    press(*e, SDL_SCANCODE_D, 5);
    REQUIRE(action.aim);
    CHECK(glm::length(*action.aim - point) < .001f);
    CHECK(reg.get<anim::Animator>(hero).direction == anim::Direction::NW);
    REQUIRE(e->step(7));
    const auto shots = reg.view<rpg::Projectile>();
    REQUIRE(shots.size() == 1);
    const auto& v = reg.get<rpg::Projectile>(*shots.begin()).velocity;
    const auto delta = glm::vec2{point.x - t.x, point.y - t.y};
    CHECK(glm::dot(glm::normalize(glm::vec2(v)), glm::normalize(delta)) > .9999f);
}

TEST_CASE("Ashbell keeps facing aim for controller, letterbox and a cursor on the caster") {
    auto e = training({700, 400});
    REQUIRE(e->step(2));
    press(*e, SDL_SCANCODE_RETURN);
    REQUIRE(e->step(4));
    auto& reg = e->scene().registry();
    const auto hero = e->players().front();
    auto& input = e->inputDevices();
    SUBCASE("controller with a parked pointer") {
        input.mouseMove({80, 80});
        input.gamepadButton(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    }
    SUBCASE("letterbox") {
        input.mouseMove({3, 10});
        input.keyDown(SDL_SCANCODE_R);
    }
    SUBCASE("at launch point") {
        const auto& t = reg.get<scene::Transform>(hero);
        input.mouseMove(
            render::worldToWindow(e->worldLayout(), e->cameraView(), {t.x, t.y, t.z + 9}) - .5f);
        input.keyDown(SDL_SCANCODE_R);
    }
    REQUIRE(e->step(1));
    REQUIRE(reg.get<rpg::Abilities>(hero).current == "lance");
    CHECK_FALSE(reg.get<rpg::Abilities>(hero).aim);
    REQUIRE(e->step(33));
    CHECK(reg.get<rpg::Stats>(*reg.view<rpg::Boss>().begin()).block.current("hp") == 58);
}

struct DuelLog {
    std::vector<std::string> casts;
    int changes = 0, defeats = 0;
    void cast(const rpg::AbilityUsed& use) { casts.push_back(use.ability); }
    void phase(const rpg::BossPhase& phase) {
        if (phase.brain == "storm") ++changes;
    }
    void defeat(const rpg::EnemyDefeated& down) {
        if (down.enemy == "warden") ++defeats;
    }
};

TEST_CASE("Ashbell recordings win both phases with one weapon and optional feedback disabled") {
    bool ranged = false;
    SUBCASE("spear") {}
    SUBCASE("light") {
        ranged = true;
    }
    DuelLog log;
    auto e = training();
    auto settings = e->settings();
    settings.reducedMotion = true;
    settings.impactSounds = settings.vibration = false;
    settings.flashIntensity = 0;
    e->setSettings(settings);
    auto& events = e->scene().events();
    events.sink<rpg::AbilityUsed>().connect<&DuelLog::cast>(log);
    events.sink<rpg::BossPhase>().connect<&DuelLog::phase>(log);
    events.sink<rpg::EnemyDefeated>().connect<&DuelLog::defeat>(log);
    const auto path =
        source / "tests/fixtures/playtest" / (ranged ? "ashbell_light.json" : "ashbell_spear.json");
    const auto frames = nlohmann::json::parse(std::ifstream(path)).at("input");
    std::string why;
    auto record = input::InputRecording::fromJson(frames.dump(), &why);
    REQUIRE_MESSAGE(record, why);
    const int steps = static_cast<int>(record->size());
#if OBSKUR_EDITOR
    auto pending = e->assets().load<assets::Image>("devart/character.png");
    REQUIRE(pending.loading());
    REQUIRE(e->replayCapture(path));
    CHECK(pending.ready());
#else
    e->playRecording(std::move(*record));
#endif
    REQUIRE(e->step(steps));
#if OBSKUR_EDITOR
    CHECK_FALSE(e->replayFailed());
#endif
    REQUIRE(e->uiStack().top());
    CHECK(e->uiStack().top()->name() == "credits");
    CHECK(e->world().flag("game.credits"));
    CHECK(log.changes == 1);
    CHECK(log.defeats == 1);
    const auto used = [&](const char* id) {
        return std::ranges::find(log.casts, id) != log.casts.end();
    };
    CHECK(used("dodge"));
    CHECK(used("toll"));
    CHECK(used("cinder"));
    CHECK(used("thrust") == !ranged);
    CHECK(used("lance") == ranged);
    press(*e, SDL_SCANCODE_RETURN);
    fresh(*e);
}
} // namespace
