#include "audio/audio_engine.hpp"
#include "render_fixture.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/dialogue/timeline.hpp"
#include "sim/anim/animator.hpp"
#include "sim/scene/components.hpp"
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
using namespace obskur;
using rpg::Track;
namespace fs = std::filesystem;
struct Fixture {
    std::unique_ptr<Engine> e = test::makeRenderEngine(test::RenderEngineDesc{});
    fs::path dir;
    explicit Fixture(const char* name)
        : dir(fs::temp_directory_path() / "obskur_render_tests" / name) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        auto root = fs::path(OBSKUR_SOURCE_DIR);
        auto& files = e->assets().vfs();
        REQUIRE(files.mount(root / "assets"));
        REQUIRE(files.mount(root / "tests/fixtures"));
        REQUIRE(files.mount(root / "tests/fixtures/dialogue"));
        REQUIRE(files.mount(dir));
        CHECK(e->records().load(files).empty());
    }
    void write(rpg::Timeline cues) {
        auto bytes = rpg::serializeTimeline(cues);
        REQUIRE(bytes);
        std::ofstream(dir / "timeline-test.json", std::ios::binary) << *bytes;
    }
    void tap(SDL_Scancode code) {
        e->inputDevices().keyDown(static_cast<std::uint16_t>(code));
        REQUIRE(e->step(1));
        e->inputDevices().keyUp(static_cast<std::uint16_t>(code));
        REQUIRE(e->step(1));
    }
    entt::entity actor() {
        auto entity = e->scene().spawn({0, 0, 0});
        e->scene().registry().emplace<scene::Name>(entity).name = "keeper";
        return entity;
    }
};

TEST_CASE(
    "authored timeline restores input, voice ownership, animation and camera on play and skip") {
    Fixture f("timeline-play");
    auto& e = *f.e;
    auto& reg = e.scene().registry();
    auto entity = f.actor();
    reg.emplace<anim::Animator>(entity).clip = "idle";
    f.write({{Track::Camera, 0, 10, "", "", "", 10, 20},
             {Track::Animation, 0, 10, "keeper", "wave"},
             {Track::Fade, 0, 5, "", "out"},
             {Track::Fade, 5, 5, "", "in"},
             {Track::Speech, 1, 9, "keeper", "Welcome"},
             {Track::Music, 0, 12, "", "combat/ring.wav"},
             {Track::Ambience, 0, 12, "", "combat/hurt.wav"},
             {Track::Sound, 1, 10, "", "combat/bow.wav"},
             {Track::Reward, 10, 0, "", "silver", "gift", 0, 0, 48, 5}});
    auto& d = e.cutscene();
    const auto initial = e.camera().position;
    REQUIRE(e.audio());
    e.playSound("combat/sweep.wav", scene::AudioBus::Sfx);
    REQUIRE(e.step(1));
    REQUIRE(e.audio()->voiceCount() == 1);
    for (bool skip : {false, true}) {
        e.world().erase("timeline.test.grant.gift");
        e.world().erase("silver");
        REQUIRE_MESSAGE(d.playTimeline("test"), d.timelineError());
        CHECK_FALSE(d.playTimeline("test"));
        e.inputDevices().keyDown(SDL_SCANCODE_RETURN);
        REQUIRE(e.step(1));
        CHECK_FALSE(e.scene().input().pressed("confirm"));
        e.inputDevices().keyUp(SDL_SCANCODE_RETURN);
        REQUIRE(e.step(4));
        CHECK(e.audio()->voiceCount() == 4);
        CHECK(e.camera().position != initial);
        CHECK(reg.get<anim::Animator>(entity).clip == "wave");
        CHECK(e.scriptLine() == "Welcome");
        CHECK(e.world().integer("silver") == 0);
        if (skip) d.skip();
        REQUIRE(e.step(skip ? 1 : 10));
        CHECK_FALSE(d.active());
        CHECK(d.timelineError().empty());
        CHECK(e.world().integer("silver") == 5);
        CHECK(e.camera().position == initial);
        CHECK(e.audio()->voiceCount() == 1);
        CHECK(e.scriptLine().empty());
        CHECK(reg.get<anim::Animator>(entity).clip == "idle");
        e.inputDevices().keyDown(SDL_SCANCODE_RETURN);
        REQUIRE(e.step(1));
        CHECK(e.scene().input().pressed("confirm"));
        e.inputDevices().keyUp(SDL_SCANCODE_RETURN);
        REQUIRE(e.step(1));
        REQUIRE(d.playTimeline("test"));
        d.skip();
        REQUIRE(e.step(1));
        CHECK_FALSE(d.active());
        CHECK(e.world().integer("silver") == 5);
        CHECK(e.audio()->voiceCount() == 1);
    }
}
TEST_CASE("skip waits at Ink choices and the player can choose the last option before the grant") {
    Fixture f("timeline-choices");
    auto& e = *f.e;
    auto actor = f.actor();
    e.scene().registry().emplace<rpg::Npc>(actor).def = "mira";
    auto player = e.scene().spawn({20, 20, 0});
    e.scene().registry().emplace<rpg::PlayerController>(player);
    e.scene().camera().follow(player, {0, 20});
    f.write({{Track::Camera, 0, 1, "", "", "", 10, 20},
             {Track::Talk, 1, 0, "keeper", "town"},
             {Track::Reward, 1, 0, "", "silver", "gift"}});
    auto& d = e.cutscene();
    REQUIRE(d.playTimeline("test"));
    d.skip();
    REQUIRE(e.step(20));
    REQUIRE(e.dialogue().active());
    const auto& view = e.dialogue().view();
    REQUIRE(view.choices.size() == 3);
    CHECK(view.choices.back() == "Leave");
    CHECK_FALSE(view.typing);
    CHECK(e.world().integer("silver") == 0);
    CHECK(d.active());
    f.tap(SDL_SCANCODE_DOWN);
    f.tap(SDL_SCANCODE_DOWN);
    f.tap(SDL_SCANCODE_RETURN);
    REQUIRE(e.step(4));
    CHECK_FALSE(d.active());
    CHECK_FALSE(e.dialogue().active());
    CHECK(e.world().integer("silver") == 1);
    CHECK(e.world().integer("quest.stage") == 0);
    CHECK(e.scene().camera().target() == player);
}
TEST_CASE(
    "timeline rejects bad sources and actors and releases on interruption or command failure") {
    Fixture f("timeline-errors");
    auto& e = *f.e;
    auto& d = e.cutscene();
    auto reject = [&] {
        CHECK_FALSE(d.playTimeline("test"));
        CHECK_FALSE(d.timelineError().empty());
        CHECK_FALSE(d.active());
    };
    CHECK_FALSE(d.playTimeline("../test"));
    e.uiStack().push("pause");
    reject();
    e.uiStack().pop();
    reject();
    std::ofstream(f.dir / "timeline-test.json") << "{";
    reject();
    f.write({{Track::Sound, 0, 5, "", "missing.wav"}});
    reject();
    f.write({{Track::Animation, 0, 5, "keeper", "wave"}});
    reject();
    auto actor = f.actor();
    reject();
    f.write({{Track::Music, 0, 20, "", "combat/ring.wav"},
             {Track::Move, 3, 7, "keeper"},
             {Track::Reward, 10, 0, "", "silver", "gift"}});
    auto view = e.camera().position;
    REQUIRE(d.playTimeline("test"));
    REQUIRE(e.step(2));
    REQUIRE(e.audio()->voiceCount() == 1);
    REQUIRE(e.step(3));
    CHECK_FALSE(d.active());
    CHECK_FALSE(d.timelineError().empty());
    CHECK(e.audio()->voiceCount() == 0);
    CHECK(e.world().integer("silver") == 0);
    CHECK(e.camera().position == view);
    REQUIRE(d.playTimeline("test"));
    REQUIRE(e.step(1));
    REQUIRE(d.command("end", entt::null, "", 0, 0, 0));
    CHECK(d.timelineError() == "Timeline interrupted");
    REQUIRE(e.step(3));
    CHECK_FALSE(d.active());
    CHECK(e.audio()->voiceCount() == 0);
    CHECK(e.world().integer("silver") == 0);
    f.write({{Track::Speech, 1, 2, "keeper", "Not reached"}});
    REQUIRE(d.playTimeline("test"));
    e.scene().registry().destroy(actor);
    REQUIRE(e.step(3));
    CHECK_FALSE(d.active());
    CHECK_FALSE(d.timelineError().empty());
    f.actor();
    f.actor();
    reject();
    e.world().set("silver", std::string{"full"});
    f.write({{Track::Reward, 0, 0, "", "silver", "gift"}});
    REQUIRE(d.playTimeline("test"));
    REQUIRE(e.step(1));
    CHECK_FALSE(e.world().flag("timeline.test.grant.gift"));
    CHECK(e.world().text("silver") == "full");
    CHECK_FALSE(d.timelineError().empty());
}
} // namespace
