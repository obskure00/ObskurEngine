#include "app/game_project.hpp"
#include "gfx/texture_memory.hpp"
#include "render_fixture.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/scene/state_hash.hpp"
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

TEST_CASE("courtyard framing, native art and picks follow the viewport through a resize") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    std::optional<std::uint64_t> reference;
    for (int density : {1, 4}) {
        const auto game = src / (density == 1 ? "games/courtyard" : "games/courtyard-dusk");
        for (glm::ivec2 resolution :
             {glm::ivec2{240, 135}, glm::ivec2{640, 360}, glm::ivec2{1280, 720}}) {
            CAPTURE(density);
            CAPTURE(resolution.x);
            auto desc = playerMain({}, nullptr, game.string(), (src / "assets").string());
            REQUIRE(desc.render.worldViewWidth == 240);
            REQUIRE(desc.render.artPixelsPerUnit == density);
            desc.render.resolution = resolution;
            desc.render.scaleMode = ScaleMode::IntegerLetterbox;
            desc.window.width = resolution.x;
            desc.window.height = resolution.y;
            auto e = Engine::create(desc, {.hidden = true, .captureFrames = true});
            REQUIRE(e);
            REQUIRE(desc.start);
            desc.start(*e);
            e->assets().waitAll();
            REQUIRE(e->players().size() == 1);
            REQUIRE(e->terrainMap());
            CHECK(e->terrainMap()->tileSize() == 16);
            CHECK(e->scene().map().levelHeight() == 16);
            const auto rider = e->players().front();
            auto& reg = e->scene().registry();
            auto check = [&] {
                REQUIRE(e->step(3));
                const auto& layout = e->worldLayout();
                auto& camera = e->cameraView();
                CHECK(e->outputLayout().targetSize == resolution);
                CHECK(layout.targetSize == glm::ivec2(240, 135) * density);
                CHECK(e->lastTarget().width == 240 * density);
                CHECK(e->lastUi().width == resolution.x);
                CHECK(e->renderStats().lights == 1);
                CHECK(e->renderStats().blobShadows >= 3);
                const auto& t = reg.get<scene::Transform>(rider);
                CHECK(t.x == 160);
                CHECK(t.y == 160);
                CHECK(t.z == 16);
                const auto pixel = render::worldToWindow(layout, camera, {t.x, t.y, t.z + 14});
                const auto local = render::windowToTarget(e->outputLayout(), pixel);
                CHECK(local.x == doctest::Approx(float(resolution.x) * .5f));
                // The camera follows 12 units above the feet. Sample two units higher.
                const float expectedY =
                    float(layout.targetSize.y / 2 - 2 * density) / float(layout.targetSize.y);
                CHECK(local.y / float(resolution.y) == doctest::Approx(expectedY));
                const auto pick = render::windowToFramebuffer(layout, camera, pixel + .5f);
                REQUIRE(pick);
                CHECK(e->pickEntity(*pick) == rider);
                int seen = 0;
                for (auto [entity, name, transform] :
                     reg.view<scene::Name, scene::Transform>().each()) {
                    if (name.name != "tree2" && name.name != "chapel3") continue;
                    ++seen;
                    glm::vec3 p{transform.x, transform.y, transform.z + 18};
                    auto at = render::worldToWindow(layout, camera, p);
                    const auto landmark = render::windowToTarget(e->outputLayout(), at);
                    const float expectedX = name.name == "tree2" ? 52.f : 182.f;
                    CHECK(landmark.x / float(resolution.x) == doctest::Approx(expectedX / 240.f));
                    auto sample = render::windowToFramebuffer(layout, camera, at + .5f);
                    REQUIRE(sample);
                    CHECK(e->pickEntity(*sample) == entity);
                    auto world = render::windowToWorld(layout, camera, at, p.z);
                    REQUIRE(world);
                    CHECK(world->x == doctest::Approx(p.x));
                    CHECK(world->y == doctest::Approx(p.y));
                }
                CHECK(seen == 2);
            };
            check();
            int count = 0;
            SDL_Window** windows = SDL_GetWindows(&count);
            SDL_Window* window = windows && count == 1 ? windows[0] : nullptr;
            SDL_free(windows);
            REQUIRE(window);
            REQUIRE(SDL_SetWindowSize(window, resolution.x + 80, resolution.y + 60));
            REQUIRE(SDL_SyncWindow(window));
            check();
            // SDL window dimensions are in points on high-DPI displays.
            glm::ivec2 pixels{};
            REQUIRE(SDL_GetWindowSizeInPixels(window, &pixels.x, &pixels.y));
            const auto dest = e->worldLayout().dest;
            CHECK(dest.pos == (pixels - dest.size) / 2);
            REQUIRE(dest.pos.x > 0);
            CHECK_FALSE(render::windowToFramebuffer(e->worldLayout(), e->cameraView(),
                                                    glm::vec2(dest.pos) - glm::vec2(.5f, 0)));
            e->inputDevices().keyDown(SDL_SCANCODE_D);
            REQUIRE(e->step(6));
            e->inputDevices().keyUp(SDL_SCANCODE_D);
            const auto hash = scene::stateHash(e->scene());
            if (!reference) reference = hash;
            CHECK(hash == *reference);
            e->terrainMap()->setLevel({10, 10}, 2);
            e->terrainCellChanged({10, 10});
            CHECK(e->scene().map().topZ({10, 10}) == 32);
            CHECK(e->terrain().map()->topZ({10, 10}) == 32 * density);
            e->transition({.kind = Engine::TransitionKind::Dissolve, .seconds = .05f});
            REQUIRE(e->step(5));
            CHECK_FALSE(e->transitioning());
        }
    }
}

TEST_CASE("invalid native art settings fail before creating a graphics context") {
    using namespace obskur;
    AppDesc desc;
    for (int density : {0, 5}) {
        desc.render.artPixelsPerUnit = density;
        CHECK_FALSE(Engine::create(desc, {.hidden = true}));
    }
    desc.render.artPixelsPerUnit = 4;
    for (int width : {-1, 1025}) {
        desc.render.worldViewWidth = width;
        CHECK_FALSE(Engine::create(desc, {.hidden = true}));
    }
}

TEST_CASE("texture memory stays within the Full dusk courtyard budget") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto desc =
        playerMain({}, nullptr, (src / "games/courtyard-dusk").string(), (src / "assets").string());
    desc.render.resolution = {1280, 720};
    desc.render.scaleMode = ScaleMode::IntegerLetterbox;
    desc.window.width = 1280;
    desc.window.height = 720;
    gfx::resetTexturePeak();
    auto engine = Engine::create(desc, {.hidden = true, .audio = false});
    REQUIRE(engine);
    REQUIRE(desc.start);
    desc.start(*engine);
    engine->assets().waitAll();
    auto& scene = engine->scene();
    scene.camera().stopFollowing();
    auto& env = scene.environment();
    env.terrainShadows = true;
    env.bloomIntensity = 1.5f;
    env.fogHeight = 30.f;
    env.fogDensity = .03f;
    engine->camera().position = {-30.f, 124.5f};
    REQUIRE(engine->step(2));
    const auto& memory = gfx::textureMemory();
    const auto baseline = memory.current;
    CAPTURE(baseline);
    CHECK(memory.peak <= 48u * 1024u * 1024u);
    CHECK(memory.byGroup[static_cast<std::size_t>(gfx::TextureGroup::Output)] == 960u * 540u * 8u);
    CHECK(memory.byGroup[static_cast<std::size_t>(gfx::TextureGroup::Bloom)] > 0);
    gfx::resetTexturePeak();
    engine->camera().position = {29.5f, 139.375f};
    REQUIRE(engine->step(2));
    CHECK(memory.peak == baseline);
    CHECK(memory.current == baseline);
}
