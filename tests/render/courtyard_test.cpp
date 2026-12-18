#include "app/game_project.hpp"
#include "core/projection.hpp"
#include "gfx/texture_memory.hpp"
#include "render/gbuffer.hpp"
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

TEST_CASE("soft shadow study at the chapel steps and four fence posts") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto desc =
        playerMain({}, nullptr, (src / "games/courtyard").string(), (src / "assets").string());
    auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
    REQUIRE(engine);
    REQUIRE(desc.start);
    desc.start(*engine);
    auto& world = engine->scene();
    world.camera().stopFollowing();
    engine->camera().position = {0, 132};
    auto& reg = world.registry();
    auto& env = world.environment();
    env.timeOfDay = 9;
    env.sunIntensity = 1;
    env.ambient = .4f;
    // The four post centres in draw.py project along the rail's (32,-32) segment.
    for (float offset : {1.f, 10.5f, 21.5f, 30.5f}) {
        auto post = world.spawn({154 + offset, 210 - offset, 16});
        reg.emplace<scene::Occluder>(post, scene::Occluder{.radius = 2, .top = 13});
    }
    const auto actor = engine->spawnPrefab("prefabs/Warden.json", {174, 143, 16});
    REQUIRE(reg.valid(actor));
    engine->assets().waitAll();
    auto& blob = reg.get<scene::BlobShadow>(actor);
    auto& foot = reg.get<scene::Transform>(actor);
    auto compare = [&](const char* name) {
        REQUIRE(engine->step(2));
        auto result = test::checkGolden(name, engine->lastTarget(), 0, test::defaultGoldenConfig());
        CHECK_MESSAGE(result.passed, result.message);
        return engine->gbuffer().readShadow();
    };
    env.terrainShadows = false;
    for (auto [e, b] : reg.view<scene::BlobShadow>().each()) b.enabled = false;
    const auto painted = compare("steps_painted");
    CHECK(engine->renderStats().blobShadows == 0);
    for (auto [e, b] : reg.view<scene::BlobShadow>().each()) b.enabled = true;
    const auto contacts = compare("steps_contacts");
    CHECK_FALSE(contacts == painted);
    env.terrainShadows = true;
    const auto crisp = compare("steps_crisp");
    CHECK(engine->renderStats().occluders == 4);
    CHECK_FALSE(crisp == contacts);
    engine->setQuality({.softShadows = true});
    const auto soft = compare("steps_soft");
    int partial = 0;
    for (int y = 85; y < 118; ++y)
        for (int x = 50; x < 158; ++x) {
            const auto g = soft.at(x, y).g;
            if (g > 0 && g < 255) ++partial;
        }
    CHECK(partial > 0);
    // Isolate the moving contact in S.r, even where cast shadows overlap.
    for (auto [e, b] : reg.view<scene::BlobShadow>().each()) b.enabled = e == actor;
    for (int step = 0; step < 12; ++step) {
        foot.x = 170.f + .5f * float(step);
        foot.y = 146.f - .5f * float(step);
        foot.z = 16;
        engine->camera().position.x = .5f * float(step);
        REQUIRE(engine->step(2));
        const auto mask = engine->gbuffer().readShadow();
        const auto centre =
            glm::ivec2(obskur::project({foot.x, foot.y, foot.z})) - engine->cameraView().origin;
        int covered = 0;
        for (int y = centre.y - 4; y <= centre.y + 4; ++y)
            for (int x = centre.x - 9; x <= centre.x + 9; ++x)
                if (mask.at(x, y).r < 255) ++covered;
        CAPTURE(step);
        CHECK(covered > 0);
    }
    int previous = 100000;
    for (float height : {0.f, 24.f, 48.f}) {
        foot.z = 16 + height;
        REQUIRE(engine->step(2));
        const auto mask = engine->gbuffer().readShadow();
        int weight = 0;
        for (std::size_t i = 0; i < mask.pixels.size(); i += 4) weight += 255 - mask.pixels[i];
        CAPTURE(height);
        CHECK(weight > 0);
        CHECK(weight < previous);
        previous = weight;
    }
    blob.enabled = false;
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().blobShadows == 0);
}
