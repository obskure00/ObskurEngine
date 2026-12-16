// A scripted cutscene under Engine::step (roadmap M10.5, ARCHITECTURE.md §14): coroutines wait,
// say a line that the engine shows along the bottom of the view, and walk an actor. Two runs
// from scratch give the same frames, step for step.

#include "render_fixture.hpp"

#include "core/log.hpp"
#include "script/script_host.hpp"
#include "sim/assets/image.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;
namespace scene = obskur::scene;

std::filesystem::path cutsceneFolder() {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / "cutscene";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "prefabs");
    std::filesystem::create_directories(dir / "scripts");
    REQUIRE(obskur::assets::savePng(obskur::assets::Image(8, 12, {220, 180, 90, 255}),
                                    dir / "prefabs" / "guide.png"));
    std::ofstream(dir / "prefabs" / "guide.json", std::ios::binary)
        << R"({"components": {"Sprite": {"image": "guide.png", "pivot": [4, 11]}}})";
    std::ofstream(dir / "scripts" / "intro.lua", std::ios::binary) << R"(
        function on_spawn(self)
            local x, y, z = self:position()
            wait(0.25)
            say("Welcome!", 0.25)
            move_to(self, x + 24, y, 120)
            self.Sprite.tint = "#ff8080"
            events.emit("intro_done")
            _G.done_step = scene.step()
        end
    )";
    return dir;
}

struct Run {
    std::vector<std::uint64_t> hashes;
    std::vector<std::string> lines;
    float startX = 0.0f;
    float endX = 0.0f;
    std::int64_t doneStep = -1;
    glm::u8vec4 boxPixel{};
};

Run runCutscene(const std::filesystem::path& folder) {
    Run run;
    auto engine = makeRenderEngine(RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets")); // the font
    REQUIRE(engine->assets().vfs().mount(folder));
    REQUIRE(engine->scripts() != nullptr);
    const glm::vec2 c = engine->camera().position;
    const glm::vec3 centre{c.y + c.x / 2.0f, c.y - c.x / 2.0f, 0.0f};
    std::string error;
    const entt::entity guide = engine->spawnPrefab("prefabs/guide.json", centre, &error);
    REQUIRE_MESSAGE(guide != entt::null, error);
    engine->assets().waitAll(); // the image is ready before the cutscene's first frame
    auto& reg = engine->scene().registry();
    run.startX = reg.get<scene::Transform>(guide).x;
    reg.emplace<obskur::script::Script>(guide, obskur::script::Script{.path = "scripts/intro.lua"});

    for (int i = 0; i < 48; ++i) {
        REQUIRE(engine->step(1));
        run.hashes.push_back(engine->lastTargetHash());
        if (run.lines.empty() || run.lines.back() != engine->scriptLine()) {
            run.lines.push_back(engine->scriptLine());
        }
        if (engine->scriptLine() == "Welcome!") {
            run.boxPixel = engine->lastTarget().at(6, engine->outputLayout().targetSize.y - 8);
        }
    }
    CHECK(engine->scripts()->failedCount() == 0);
    CHECK(engine->scripts()->taskCount() == 0);
    run.endX = reg.get<scene::Transform>(guide).x;
    run.doneStep = engine->scripts()->runtime().lua()["done_step"].get_or<std::int64_t>(-1);
    CHECK(reg.get<scene::Sprite>(guide).tint == glm::u8vec4(255, 128, 128, 255));
    return run;
}

} // namespace

TEST_CASE("a scripted cutscene runs deterministically under Engine::step") {
    const auto folder = cutsceneFolder();
    const Run a = runCutscene(folder);
    const Run b = runCutscene(folder);

    CHECK(a.lines == std::vector<std::string>{"", "Welcome!", ""});
    CHECK(a.endX == doctest::Approx(a.startX + 24.0f));
    CHECK(a.doneStep > 0);
    // The say box is drawn over the world while the line shows.
    CHECK(a.boxPixel.r < 40);
    CHECK(a.boxPixel.b < 60);
    // The same frames, step for step, and the same result.
    CHECK(a.hashes == b.hashes);
    CHECK(a.doneStep == b.doneStep);
    CHECK(a.endX == b.endX);
    // The guide moved on screen: frames differ over the cutscene.
    CHECK(a.hashes.front() != a.hashes.back());
}

TEST_CASE("editing the demo's door script changes the door without a restart") {
    // The demo_m9 door script, copied so the test can edit it.
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / "door";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "scripts" / "demo_m9");
    const auto script = dir / "scripts" / "demo_m9" / "door.lua";
    std::filesystem::copy_file(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets" / "scripts" /
                                   "demo_m9" / "door.lua",
                               script);

    auto engine = makeRenderEngine(RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(engine->assets().vfs().mount(dir));
    auto& scene = engine->scene();
    scene.setMap(obskur::world::TileMap({.size = {8, 8}}));
    auto& reg = scene.registry();
    const entt::entity door = scene.spawn({64.0f, 64.0f, 0.0f});
    reg.emplace<obskur::physics::Trigger>(
        door, obskur::physics::Trigger{.halfExtents = {8.0f, 8.0f}, .bottom = 0.0f, .top = 24.0f});
    reg.emplace<scene::Light>(door, scene::Light{.intensity = 0.2f, .radius = 36.0f});
    reg.emplace<obskur::script::Script>(door,
                                        obskur::script::Script{.path = "scripts/demo_m9/door.lua"});
    const entt::entity hero = scene.spawn({20.0f, 20.0f, 0.0f});
    reg.emplace<obskur::physics::Body>(hero, obskur::physics::Body{});
    reg.emplace<scene::Name>(hero, scene::Name{"hero"});

    const auto visit = [&](std::string_view expected) {
        scene.teleport(hero, {64.0f, 64.0f, 0.0f});
        bool greeted = false;
        for (int i = 0; i < 10 && !greeted; ++i) {
            REQUIRE(engine->step(1));
            greeted = engine->scriptLine() == expected;
        }
        CHECK_MESSAGE(greeted, expected);
        const float lit = reg.get<scene::Light>(door).intensity;
        scene.teleport(hero, {20.0f, 20.0f, 0.0f});
        REQUIRE(engine->step(3));
        return lit;
    };
    CHECK(visit("The chapel door creaks open.") == doctest::Approx(1.6f));
    CHECK(reg.get<scene::Light>(door).intensity == doctest::Approx(0.2f)); // left: dim again

    // Edit the greeting and the glow, as someone would in an editor, and poll as tick() does.
    std::ifstream in(script, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    in.close();
    const auto replace = [&](std::string_view from, std::string_view to) {
        const auto at = text.find(from);
        REQUIRE(at != std::string::npos);
        text.replace(at, from.size(), to);
    };
    replace("The chapel door creaks open.", "Welcome back.");
    replace("glow = 1.6", "glow = 3.0");
    std::ofstream(script, std::ios::binary | std::ios::trunc) << text;
    std::filesystem::last_write_time(script, std::filesystem::last_write_time(script) +
                                                 std::chrono::seconds(2));
    CHECK(engine->pollHotReload() >= 1);

    CHECK(visit("Welcome back.") == doctest::Approx(3.0f));
    const sol::table env = engine->scripts()->environment(door);
    CHECK(env["visits"].get<int>() == 2); // the count survived the reload
    CHECK(engine->scripts()->failedCount() == 0);

    // The console's Lua line reaches the same world.
    obskur::log::clearHistory();
    CHECK(engine->runConsoleLine("find('hero'):name()"));
    bool printed = false;
    for (const auto& entry : obskur::log::history()) printed = printed || entry.text == "= hero";
    CHECK(printed);
}
