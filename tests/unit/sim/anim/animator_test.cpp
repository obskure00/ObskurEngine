#include "sim/anim/animator.hpp"

#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace obskur::anim;
using obskur::assets::AssetManager;
using obskur::assets::Handle;

namespace {

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures" / "aseprite";
constexpr float kDt = 1.0f / 60.0f;

struct Recorded {
    std::vector<std::string> names;
    std::vector<int> frames;
};

// Advances n fixed steps and returns the sheet frame shown after the last one.
int run(Animator& a, const SpriteSheet& sheet, int n, Recorded* events = nullptr) {
    int frame = -1;
    for (int i = 0; i < n; ++i) {
        frame = advance(a, sheet, kDt, [&](const FrameEvent& e, int) {
            if (events) {
                events->names.push_back(e.name);
                events->frames.push_back(e.frame);
            }
        });
    }
    return frame;
}

} // namespace

TEST_CASE("Animator: frames advance by their durations in fixed steps, with frame events") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const Handle<SpriteSheet> handle = assets.loadNow<SpriteSheet>("hero.json");
    const SpriteSheet& sheet = *handle;

    // walk_e: four 120 ms frames (sheet 4–7). A step is 16 667 µs: frame k lasts until the
    // step whose total time first reaches 120 000·k µs, so frame 1 starts on step 8.
    Animator a;
    a.play("walk", Direction::E);
    Recorded events;
    CHECK(run(a, sheet, 1, &events) == 4);
    CHECK(events.names.empty()); // walk_e has no event on its first frame
    CHECK(run(a, sheet, 6) == 4);  // 7 steps = 116 669 µs
    CHECK(run(a, sheet, 1, &events) == 5); // step 8: 133 336 µs
    CHECK(events.frames == std::vector<int>{1});
    CHECK(events.names == std::vector<std::string>{"footstep"});
    // A whole cycle is 480 ms = 28.8 steps: after 29 steps it is back on frame 4.
    CHECK(run(a, sheet, 21, &events) == 4);
    CHECK(events.frames == std::vector<int>{1, 3});
    CHECK(a.cycles == 1);

    // Turning within the set keeps the frame and its time; the west clip is east flipped.
    CHECK(run(a, sheet, 8) == 5);
    a.play("walk", Direction::N);
    CHECK(run(a, sheet, 1) == 9);
    CHECK_FALSE(a.flip);
    a.play("walk", Direction::W);
    CHECK(run(a, sheet, 1) == 5);
    CHECK(a.flip);

    // A new clip restarts: idle ping-pongs 12 13 14 13 (200, 200, 260, 200 ms).
    a.play("idle", Direction::W);
    CHECK(run(a, sheet, 1) == 12);
    CHECK_FALSE(a.flip);
    CHECK(run(a, sheet, 12) == 13); // 13 steps = 216 671 µs
    CHECK(run(a, sheet, 12) == 14); // 25 steps = 416 675 µs
    CHECK(run(a, sheet, 16) == 13); // 41 steps = 683 347 µs (14 ends at 660 000)
    CHECK(run(a, sheet, 12) == 12); // 53 steps: back to the start after 860 ms

    // speed scales time; a paused animator holds its frame.
    a.speed = 2.0f;
    a.play("walk", Direction::S);
    CHECK(run(a, sheet, 4) == 1); // 4 double steps = 133 336 µs
    a.playing = false;
    CHECK(run(a, sheet, 30) == 1);
}

TEST_CASE("Animator: a clip with a repeat count holds its last frame; unknown clips show nothing") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const Handle<SpriteSheet> handle = assets.loadNow<SpriteSheet>("hero.json");
    const SpriteSheet& sheet = *handle;

    Animator a;
    a.play("attack", Direction::E); // 80, 80, 160 ms, once
    Recorded events;
    CHECK(run(a, sheet, 4, &events) == 15); // 66 668 µs
    CHECK(run(a, sheet, 1, &events) == 16); // 83 335 µs: past the first 80 ms
    CHECK(events.names == std::vector<std::string>{"hitbox:on"});
    CHECK(run(a, sheet, 100, &events) == 17);
    CHECK(a.finished);
    CHECK(events.names == std::vector<std::string>{"hitbox:on", "hitbox:off"});
    CHECK(run(a, sheet, 100) == 17);

    // Playing it again from another clip restarts it.
    a.play("idle");
    run(a, sheet, 1);
    a.play("attack", Direction::W);
    CHECK(run(a, sheet, 1) == 15);
    CHECK(a.flip);
    CHECK_FALSE(a.finished);

    Animator none;
    none.play("swim", Direction::S);
    CHECK(run(none, sheet, 3) == -1);
    CHECK(none.clipIndex == -1);

    CHECK(directionOf(obskur::scene::Facing::West) == Direction::W);
    CHECK(directionOf(obskur::scene::Facing::North) == Direction::N);
}

TEST_CASE("Animator system: the scene animates sprites and delivers frame events") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const Handle<SpriteSheet> hero = assets.loadNow<SpriteSheet>("hero.json");

    obskur::scene::Scene scene;
    scene.setAssets(&assets);
    const auto e = scene.spawn({0.0f, 0.0f, 0.0f});
    auto& sprite = scene.registry().emplace<obskur::scene::Sprite>(e);
    auto& animator = scene.registry().emplace<Animator>(e);
    animator.sheet = hero.id();
    animator.play("walk", Direction::W);

    std::vector<std::string> received;
    struct Listener {
        std::vector<std::string>* out;
        void on(const AnimationEvent& ev) {
            out->push_back(ev.name + "@" + std::to_string(ev.frame));
        }
    } listener{&received};
    scene.events().sink<AnimationEvent>().connect<&Listener::on>(listener);

    scene.step(kDt);
    CHECK(sprite.image == hero.id());
    CHECK(sprite.srcPos == glm::ivec2(64, 0)); // walk_e's first frame, drawn flipped
    CHECK(sprite.srcSize == glm::ivec2(16, 24));
    CHECK((sprite.flip & 1) == 1);
    CHECK(sprite.pivot == glm::ivec2(16 - 1 - 8, 23)); // the foot texel, mirrored
    for (int i = 0; i < 8; ++i) scene.step(kDt);
    CHECK(sprite.srcPos == glm::ivec2(80, 0));
    CHECK(received == std::vector<std::string>{"footstep@1"});

    // Facing east draws unflipped; the pivot comes back.
    scene.registry().get<Animator>(e).play("walk", Direction::E);
    scene.step(kDt);
    CHECK((sprite.flip & 1) == 0);
    CHECK(sprite.pivot == glm::ivec2(8, 23));

    // Without assets, or with a sheet that is not loaded, the system leaves the sprite alone.
    scene.registry().get<Animator>(e).sheet = obskur::assets::kNoAsset;
    sprite.srcPos = {1, 1};
    scene.step(kDt);
    CHECK(sprite.srcPos == glm::ivec2(1, 1));
    scene.setAssets(nullptr);
    scene.step(kDt);
    CHECK(sprite.srcPos == glm::ivec2(1, 1));

    // The animator is reflected.
    CHECK(obskur::scene::findComponent("Animator"));
}

TEST_CASE("Animator: a shortened live clip keeps a valid pose without replaying frame events") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const auto source = assets.loadNow<SpriteSheet>("hero.json");
    REQUIRE(source.ready());
    const auto live = assets.add("live", *source);
    SpriteSheet sheet = *live;
    Animator a;
    a.play("walk", Direction::W);
    REQUIRE(run(a, *live, 23) == 7);
    REQUIRE(a.position == 3);
    auto& clip = sheet.clips.at(static_cast<std::size_t>(a.clipIndex));
    clip.to = clip.from + 1;
    clip.sequence.resize(2);
    clip.events = {{0, "start"}, {1, "step"}};
    SUBCASE("paused with the same tag index") {
        a.playing = false;
    }
    SUBCASE("playing while turning into another shortened view") {
        auto& next = sheet.clips.at(static_cast<std::size_t>(sheet.findClip("walk_n")));
        next.to = next.from + 1;
        next.sequence.resize(2);
        next.events = clip.events;
        a.play("walk", Direction::N);
    }
    const auto update = assets.add("live", std::move(sheet));
    REQUIRE(update.id() == live.id());
    // Resolve separately to check the cursor before it is used for playback.
    CHECK_FALSE(detail::resolve(a, *live));
    REQUIRE(a.position == 1);
    CHECK(a.elapsedUs == 0);
    CHECK(a.flip == (a.direction == Direction::W));
    Recorded events;
    CHECK(run(a, *live, 1, &events) == (a.flip ? 5 : 9));
    CHECK(events.names.empty());
    a.playing = true;
    CHECK(run(a, *live, 8, &events) == (a.flip ? 4 : 8));
    CHECK(events.names == std::vector<std::string>{"start"});
}

TEST_CASE("Animator: editing a completed one-shot does not replay a committed attack") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const auto source = assets.loadNow<SpriteSheet>("hero.json");
    REQUIRE(source.ready());
    SpriteSheet sheet = *source;
    Animator a;
    a.play("attack", Direction::E);
    REQUIRE(run(a, sheet, 30) == 17);
    REQUIRE(a.finished);
    auto& clip = sheet.clips.at(static_cast<std::size_t>(a.clipIndex));
    clip.sequence.resize(1);
    clip.to = clip.from;
    clip.events = {{0, "hitbox:on"}};
    Recorded events;
    CHECK(run(a, sheet, 30, &events) == 15);
    CHECK(a.finished);
    CHECK(a.cycles == 1);
    CHECK(events.names.empty());
    clip.sequence.clear();
    CHECK(run(a, sheet, 1, &events) == -1);
    CHECK(a.clipIndex == -1);
    CHECK(events.names.empty());
    clip.sequence.push_back(clip.from);
    CHECK(run(a, sheet, 1, &events) == 15);
    CHECK_FALSE(a.finished);
    CHECK(events.names == std::vector<std::string>{"hitbox:on"});
}

TEST_CASE("Animator: negative pose resets the clock and a valid paused pose keeps its time") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const auto sheet = assets.loadNow<SpriteSheet>("hero.json");
    REQUIRE(sheet.ready());
    Animator a;
    a.play("walk", Direction::E);
    REQUIRE(run(a, *sheet, 9) == 5);
    const auto elapsed = a.elapsedUs;
    REQUIRE(elapsed > 0);
    a.playing = false;
    CHECK(run(a, *sheet, 1) == 5);
    CHECK(a.elapsedUs == elapsed);
    a.position = -1;
    CHECK(run(a, *sheet, 1) == 4);
    CHECK(a.elapsedUs == 0);
}
