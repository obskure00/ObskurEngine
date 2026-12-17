#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_walls.hpp"
#include "support/golden.hpp"

#include <filesystem>

namespace {
using namespace obskur;
TEST_CASE("courtyard art plate and lantern on either side of the fence") {
    auto engine = test::makeRenderEngine({.window = {480, 270}, .resolution = {240, 135}});
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    REQUIRE(engine->assets().vfs().mount(src / "assets"));
    REQUIRE(engine->assets().vfs().mount(src / "games/courtyard"));
    auto manifest = parseManifest(*engine->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    std::string why;
    REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
    engine->assets().waitAll();
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    REQUIRE(engine->players().size() == 1);
    const auto rider = engine->players().front();
    const auto& foot = reg.get<scene::Transform>(rider);
    CHECK(foot.z == 16);
    CHECK(world::groundZ(scene.map(), {160, 160}, 32).value_or(-1) == 16);
    CHECK(world::groundZ(scene.map(), {224, 224}, 32).value_or(-1) == 0);
    REQUIRE(reg.view<scene::SegmentProp>().size() == 1);
    entt::entity lantern = entt::null;
    for (auto [actor, name] : reg.view<scene::Name>().each())
        if (name.name == "lantern") lantern = actor;
    REQUIRE(reg.valid(lantern));
    CHECK(reg.get<scene::BlobShadow>(lantern).radius == 5);
    CHECK(reg.get<scene::Sprite>(lantern).pivot == glm::ivec2(6, 17));
    for (bool front : {false, true}) {
        CAPTURE(front);
        auto& t = reg.get<scene::Transform>(lantern);
        if (front) {
            t.x += 8;
            t.y += 8;
        }
        CHECK(t.x - t.y == -30);
        CHECK(t.x + t.y == (front ? 372 : 356));
        CHECK(t.z == 16);
        REQUIRE(engine->step(4));
        CHECK(engine->renderStats().blobShadows >= 3);
        CHECK(engine->renderStats().lights >= 1);
        // At this shared pixel the upper rail covers the rear lantern's stem.
        // Bringing the lantern forward puts its lamp in front of the same rail.
        auto sample = engine->lastTarget().at(90, 93);
        if (front) {
            CHECK(sample.g > 150);
            CHECK(sample.r > sample.g);
        } else {
            CHECK(sample.g < 90);
            CHECK(sample.r > sample.g);
        }
        const auto withShadow = engine->lastTarget().at(90, front ? 105 : 97);
        auto result = test::checkGolden(front ? "courtyard_front" : "courtyard_behind",
                                        engine->lastTarget(), 0, test::defaultGoldenConfig());
        CHECK_MESSAGE(result.passed, result.message);
        auto& shadow = reg.get<scene::BlobShadow>(lantern);
        shadow.enabled = false;
        REQUIRE(engine->step(1));
        if (front) CHECK(engine->lastTarget().at(90, 105).r > withShadow.r);
        shadow.enabled = true;
    }
}
} // namespace
