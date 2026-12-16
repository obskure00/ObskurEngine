// A scripted cutscene under Engine::step (roadmap M10.5, ARCHITECTURE.md §14): coroutines wait,
// say a line that the engine shows along the bottom of the view, and walk an actor. Two runs
// from scratch give the same frames, step for step.

#include "render_fixture.hpp"

#include "script/script_host.hpp"
#include "sim/assets/image.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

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
