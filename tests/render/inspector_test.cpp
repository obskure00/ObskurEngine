// The editor's Entities and Inspector panels (roadmap M10.2, ARCHITECTURE.md §17): spawning from
// a prefab, live edits through meta, and saving back to prefab and environment JSON that load
// again with the same values. The panels' buttons become Engine::applyEditorRequests, which the
// test calls the same way.

#include "render_fixture.hpp"

#include "sim/anim/graph.hpp"
#include "sim/assets/image.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/inspect.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>

namespace {

using obskur::Engine;
using obskur::assets::Image;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;
namespace scene = obskur::scene;

std::filesystem::path freshFolder() {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / "inspector";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "prefabs");
    std::filesystem::create_directories(dir / "env");
    return dir;
}

void writeFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

glm::ivec2 centreOf(const Engine& engine, entt::entity e) {
    for (const auto& p : engine.pickEntries()) {
        if (p.entity == static_cast<std::uint32_t>(entt::to_integral(e))) {
            return {p.quad.rect[0] + p.quad.rect[2] / 2, p.quad.rect[1] + p.quad.rect[3] / 2};
        }
    }
    return {-1, -1};
}

} // namespace

TEST_CASE("the inspector edits live and saves prefabs and presets that load back the same") {
    const auto folder = freshFolder();
    REQUIRE(obskur::assets::savePng(Image(16, 16, {200, 200, 200, 255}),
                                    folder / "prefabs" / "box.png"));
    writeFile(folder / "prefabs" / "box.json", R"({
  "components": {
    "Sprite": { "image": "box.png", "pivot": [8, 15] },
    "Light": { "radius": 40, "color": "#ffcc88" }
  }
})");
    writeFile(folder / "env" / "test.json", R"({ "lit": false, "fogDensity": 0.0 })");

    auto engine = makeRenderEngine(RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(folder));
    std::string error;
    REQUIRE_MESSAGE(engine->loadEnvironment("env/test.json", &error), error);
    CHECK(engine->environmentPath() == "env/test.json");
    auto& reg = engine->scene().registry();

    // Entities: Spawn takes the box at the view's focus, names it after the file, selects it.
    engine->editorSpawnPath() = "prefabs/box.json";
    engine->applyEditorRequests({.spawn = true});
    const entt::entity box = engine->selected();
    REQUIRE(box != entt::null);
    CHECK(reg.get<scene::Name>(box).name == "box");
    CHECK(scene::entityMatches(reg, box, "box light"));
    REQUIRE(engine->step(1));
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    const glm::ivec2 at = centreOf(*engine, box);
    REQUIRE(engine->pickEntity(at) == box);
    const glm::u8vec4 grey = engine->lastTarget().at(at.x, at.y);

    // Inspector: edits apply live, and show in the next frame.
    engine->applyEditorRequests(
        {.edits = {{"Sprite", "tint", scene::FieldValue::ofText("#ff3030")},
                   {"Light", "radius", scene::FieldValue::ofNumber(72.0)},
                   {"Light", "kind", scene::FieldValue::ofText("Spot")},
                   {"Light", "radius", scene::FieldValue::ofText("wide")}}}); // refused
    CHECK(reg.get<scene::Sprite>(box).tint == glm::u8vec4(255, 48, 48, 255));
    CHECK(reg.get<scene::Light>(box).radius == 72.0f);
    CHECK(reg.get<scene::Light>(box).kind == scene::LightKind::Spot);
    CHECK(engine->editorMessage() == "Light.radius: the value does not fit");
    REQUIRE(engine->step(1));
    const glm::u8vec4 tinted = engine->lastTarget().at(at.x, at.y);
    CHECK(tinted.r > tinted.g + 60);
    CHECK(grey.r < grey.g + 10);

    // Save prefab, then spawn the saved file: the same values, the image found again.
    engine->editorPrefabPath() = "prefabs/saved/box_red.json";
    engine->applyEditorRequests({.savePrefab = true});
    CHECK(engine->editorMessage() == "saved prefabs/saved/box_red.json");
    REQUIRE(std::filesystem::exists(folder / "prefabs" / "saved" / "box_red.json"));
    engine->editorSpawnPath() = "prefabs/saved/box_red.json";
    engine->applyEditorRequests({.spawn = true});
    const entt::entity copy = engine->selected();
    REQUIRE(copy != entt::null);
    REQUIRE(copy != box);
    CHECK(reg.get<scene::Sprite>(copy).image == reg.get<scene::Sprite>(box).image);
    CHECK(reg.get<scene::Sprite>(copy).tint == reg.get<scene::Sprite>(box).tint);
    CHECK(reg.get<scene::Sprite>(copy).pivot == glm::ivec2(8, 15));
    CHECK(reg.get<scene::Light>(copy).radius == 72.0f);
    CHECK(reg.get<scene::Light>(copy).kind == scene::LightKind::Spot);
    CHECK(reg.get<scene::Name>(copy).name == "box");

    // Delete: the copy goes at the end of the step.
    engine->applyEditorRequests({.destroy = static_cast<std::uint32_t>(entt::to_integral(copy))});
    CHECK(engine->selected() == entt::null);
    REQUIRE(engine->step(1));
    CHECK_FALSE(reg.valid(copy));

    // A bad selection must not redirect the next Save preset.
    writeFile(folder / "env" / "invalid.json", R"({"exposure": 9})");
    const auto previous = engine->scene().environment();
    CHECK_FALSE(engine->loadEnvironment("env/invalid.json", &error));
    CHECK(error.find("exposure") != std::string::npos);
    CHECK(engine->scene().environment() == previous);
    CHECK(engine->environmentPath() == "env/test.json");
    engine->scene().environment().exposure = -.25f;
    // The Environment panel's Save preset writes back to the file it was loaded from.
    engine->scene().environment().fogDensity = 0.125f;
    engine->scene().environment().ambient = 0.6f;
    engine->applyEditorRequests({.saveEnvironment = true});
    CHECK(engine->editorMessage() == "saved env/test.json");
    engine->scene().environment().fogDensity = 0.0f;
    engine->scene().environment().ambient = 1.0f;
    engine->scene().environment().exposure = 0;
    REQUIRE(engine->loadEnvironment("env/test.json", &error));
    CHECK(engine->scene().environment().fogDensity == doctest::Approx(0.125f));
    CHECK(engine->scene().environment().ambient == doctest::Approx(0.6f));

    CHECK(engine->scene().environment().exposure == -.25f);
    // The panels draw with everything open (dev builds).
    engine->select(box);
    engine->setOverlayVisible(true);
    engine->setEditorPanels(true, true, true, true);
    REQUIRE(engine->step(3));
    engine->setOverlayVisible(false);
}

TEST_CASE("animation timeline leaves the live graph clock and scene pixels untouched") {
    using namespace obskur::anim;
    auto engine =
        makeRenderEngine(RenderEngineDesc{.window = {960, 540}, .resolution = {960, 540}});
    auto& assets = engine->assets();
    REQUIRE(
        assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/aseprite"));
    auto sheet = assets.loadNow<SpriteSheet>("hero.json");
    REQUIRE(sheet.ready());
    auto& reg = engine->scene().registry();
    const auto actor = engine->scene().spawn({40, 0, 0});
    reg.emplace<scene::Sprite>(actor);
    auto& a = reg.emplace<Animator>(actor);
    a.sheet = sheet.id();
    a.direction = Direction::W;
    std::string error;
    auto player = GraphPlayer::create(
        *sheet, {{"move", "walk", Direction::S, {{0, "sound:heel", 0.f}}, 4}, {"rest", "idle"}},
        {{"move", "rest", "stop", 1, 2, 6}}, error);
    REQUIRE_MESSAGE(player.has_value(), error);
    auto& graph = reg.emplace<GraphPlayer>(actor, *player);
    REQUIRE(engine->step(1));
    REQUIRE(a.flip);
    const auto pixels = engine->lastTarget();
    engine->select(actor);
    engine->setEditorPanels(false, false, false, true);
    engine->setOverlayVisible(true);
    REQUIRE(engine->step(3));
    CHECK(graph.ticks() == 4);
    CHECK(a.position == 0);
    CHECK(engine->lastTarget() == pixels);
    REQUIRE(graph.request("stop"));
    REQUIRE(engine->step(1));
    CHECK(graph.state().name == "rest");
    CHECK(graph.ticks() == 1);
    reg.remove<GraphPlayer>(actor);
    REQUIRE(engine->step(1));
    a.sheet = obskur::assets::kNoAsset;
    REQUIRE(engine->step(1));
}
