// The asset manager inside the engine (roadmap M4.1, ARCHITECTURE.md §13.3): image assets decode
// on workers, are packed into the atlas on the main thread, and draw through Sprite::image =
// handle id. A file that fails to load draws the magenta checker instead.

#include "render_fixture.hpp"

#include "render/atlas.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>

namespace {

using obskur::assets::Handle;
using obskur::assets::Image;
using obskur::assets::isOpaque;

constexpr glm::vec4 kClear{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kClear8{28, 23, 41, 255};

// 10×14 with a transparent notch, texels below the alpha cutoff (dropped) and above it (kept).
Image heroImage() {
    Image image(10, 14);
    for (int y = 0; y < 14; ++y) {
        for (int x = 0; x < 10; ++x) {
            const auto r = static_cast<std::uint8_t>(40 + x * 19);
            const auto g = static_cast<std::uint8_t>(30 + y * 13);
            const auto b = static_cast<std::uint8_t>(90 + (x ^ y) * 7);
            std::uint8_t a = 255;
            if (x + y < 3)
                a = 0;
            else if ((x * 5 + y) % 9 == 0)
                a = 100; // below 0.5: discarded
            else if ((x + y * 3) % 7 == 0)
                a = 200; // above 0.5: opaque
            image.set(x, y, {r, g, b, a});
        }
    }
    return image;
}

Image expectedFrame(const std::vector<std::pair<glm::ivec2, Image>>& sprites) {
    Image frame(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kClear8);
    for (const auto& [pos, image] : sprites) {
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const glm::u8vec4 t = image.at(x, y);
                // The frame is opaque (§9.6): alpha only chooses the texels.
                if (isOpaque(t)) frame.set(pos.x + x, pos.y + y, {t.r, t.g, t.b, 255});
            }
        }
    }
    return frame;
}

} // namespace

TEST_CASE("assets: image assets load on workers and draw; failures draw the magenta checker") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / "assets";
    std::filesystem::remove_all(dir);
    REQUIRE(obskur::assets::savePng(heroImage(), dir / "sprites" / "hero.png"));

    auto engine = obskur::test::makeRenderEngine(kClear);
    auto& assets = engine->assets();
    REQUIRE(assets.vfs().mount(dir));

    obskur::assets::LoadGroup group(assets);
    Handle<Image> hero = group.require<Image>("sprites/hero.png");
    const Handle<Image> missing = group.require<Image>("sprites/missing.png");
    assets.waitAll();
    REQUIRE(group.ready());
    CHECK(hero.ready());
    CHECK(missing.failed());

    // Both are in the atlas, keyed by their handle ids.
    const auto& images = engine->spriteImages();
    REQUIRE(images.size() > std::max(hero.id(), missing.id()));
    CHECK(images[hero.id()].size == glm::ivec2(10, 14));
    CHECK(images[missing.id()].size == glm::ivec2(16, 16));

    // As debug sprites, in painter's order.
    engine->debugSprites().push_back({.pos = {20, 30}, .region = images[hero.id()]});
    engine->debugSprites().push_back({.pos = {60, 30}, .region = images[missing.id()]});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() ==
          expectedFrame({{{20, 30}, heroImage()}, {{60, 30}, obskur::assets::placeholderImage()}}));

    // A scene sprite names the asset by its handle id.
    engine->debugSprites().clear();
    auto& scene = engine->scene();
    const auto e = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<obskur::scene::Sprite>(
        e, obskur::scene::Sprite{.image = hero.id(), .kind = obskur::scene::SpriteKind::Flat});
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().quads == 1);

    // Releasing the last handle empties the slot: the sprite stops drawing.
    const auto heroId = hero.id();
    group.clear();
    hero.reset();
    CHECK(engine->spriteImages()[heroId].size == glm::ivec2(0, 0));
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().quads == 0);
    CHECK(engine->lastTarget() ==
          Image(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kClear8));
}
