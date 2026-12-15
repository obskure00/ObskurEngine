// Hot reload (roadmap M4.7, ARCHITECTURE.md §13.3): a running engine picks up a saved map (and
// its tileset images) and edited shaders without a restart. The map is re-applied in place: the
// camera stays, and entities that are still in the map keep where they walked to.

#include "render_fixture.hpp"

#include "render/quad_batcher.hpp"
#include "sim/scene/components.hpp"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>

namespace {

namespace fs = std::filesystem;
using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

fs::path freshCopy(const char* name) {
    const fs::path dir = fs::temp_directory_path() / "obskur_render_tests" / name;
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const fs::path fixtures = fs::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";
    fs::copy(fixtures / "tiled", dir / "tiled", fs::copy_options::recursive);
    fs::copy(fixtures / "aseprite", dir / "aseprite", fs::copy_options::recursive);
    return dir;
}

std::string readAll(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void writeAll(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// Saved files may share a coarse timestamp with the original: move it on explicitly.
void touch(const fs::path& file, int seconds) {
    fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(seconds));
}

} // namespace

TEST_CASE("Hot reload: a saved map is applied in place, keeping the camera and walkers") {
    const fs::path dir = freshCopy("hot_reload_map");
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -60.0f});
    REQUIRE(engine->assets().vfs().mount(dir));
    REQUIRE(engine->loadMap("tiled/features.tmj", {.prefabFolder = "tiled/prefabs"}));
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    const glm::ivec2 origin = engine->cameraView().origin;
    const auto at = [&](glm::ivec2 w) {
        return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
    };
    // Cell (3, 0) shows grass (its centre pixel, screen (48, 32)); (0, 0) the dirt override.
    const glm::u8vec4 grass = at({48, 32});
    const glm::u8vec4 dirt = at({0, 8});
    CHECK(grass != dirt);
    CHECK(engine->pollHotReload() == 0);

    // The first hero walks somewhere; then the map is saved with dirt on (3, 0) too.
    REQUIRE(engine->mapInstance().entities.size() == 2);
    engine->scene().teleport(engine->mapInstance().entities[0], {12.0f, 52.0f, 0.0f});
    const fs::path map = dir / "tiled" / "features.tmj";
    std::string text = readAll(map);
    // The Ground layer's first row: "data":[n, 0, 0, 0, ...] → dirt on the fourth cell too.
    const std::string ground = "\"name\": \"Ground\"";
    const auto layer = text.find(ground);
    REQUIRE(layer != std::string::npos);
    const auto data = text.find("\"data\": [", layer);
    REQUIRE(data != std::string::npos);
    const auto first = text.find_first_of("0123456789", data);
    const auto comma = text.find(',', first);
    const std::string dirtGid = text.substr(first, comma - first);
    std::size_t cell = comma;
    for (int i = 0; i < 3; ++i) cell = text.find_first_of("0123456789", cell + 1);
    REQUIRE(text[cell] == '0');
    text.replace(cell, 1, dirtGid);
    writeAll(map, text);
    touch(map, 5);

    CHECK(engine->pollHotReload() == 1);
    engine->assets().waitAll(); // the reload decodes on a worker; update() applies it
    REQUIRE(engine->step(1));
    CHECK(engine->cameraView().origin == origin);
    CHECK(at({48, 32}) == dirt);
    REQUIRE(engine->mapInstance().entities.size() == 2);
    const auto& t =
        engine->scene().registry().get<obskur::scene::Transform>(engine->mapInstance().entities[0]);
    CHECK(glm::vec3(t.x, t.y, t.z) == glm::vec3(12.0f, 52.0f, 0.0f));

    // A tileset image saved with new pixels: the tiles are re-packed in place.
    const fs::path tops = dir / "tiled" / "tops.png";
    auto image = obskur::assets::loadPng(tops);
    REQUIRE(image);
    for (int y = 0; y < image->height; ++y) {
        for (int x = 64; x < 96; ++x) { // the dirt tile
            if (image->at(x, y).a > 0) image->set(x, y, {200, 40, 160, 255});
        }
    }
    REQUIRE(obskur::assets::savePng(*image, tops));
    touch(tops, 10);
    CHECK(engine->pollHotReload() == 1);
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    CHECK(at({48, 32}) == glm::u8vec4(200, 40, 160, 255));
    CHECK(at({0, 8}) == glm::u8vec4(200, 40, 160, 255));
}

TEST_CASE("Hot reload: a shader saved under shaders/ replaces the built-in one; errors keep it") {
    const fs::path dir = freshCopy("hot_reload_shader");
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -60.0f});
    REQUIRE(engine->assets().vfs().mount(dir));
    REQUIRE(engine->loadMap("tiled/two_level.tmj"));
    CHECK(engine->pollHotReload() == 0); // records the shader files: none overridden
    REQUIRE(engine->step(1));
    const glm::ivec2 origin = engine->cameraView().origin;
    const auto at = [&](glm::ivec2 w) {
        return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
    };
    const glm::u8vec4 before = at({0, 8});

    // Save a fragment shader that swaps red and blue.
    auto frag = obskur::render::QuadBatcher::builtinShader("render/quad.frag");
    REQUIRE(frag);
    const std::string line = "oColor = vec4((texel * vTint).rgb, materialId);";
    const auto pos = frag->find(line);
    REQUIRE(pos != std::string::npos);
    frag->replace(pos, line.size(), "oColor = vec4((texel * vTint).bgr, materialId);");
    const fs::path file = dir / "shaders" / "render" / "quad.frag";
    writeAll(file, *frag);
    CHECK(engine->pollHotReload() == 1);
    REQUIRE(engine->step(1));
    CHECK(at({0, 8}) == glm::u8vec4(before.b, before.g, before.r, before.a));

    // A broken save keeps the last working programs.
    writeAll(file, "this is not GLSL");
    touch(file, 5);
    CHECK(engine->pollHotReload() == 1);
    REQUIRE(engine->step(1));
    CHECK(at({0, 8}) == glm::u8vec4(before.b, before.g, before.r, before.a));

    // Removing the override goes back to the built-in source.
    fs::remove(file);
    CHECK(engine->pollHotReload() == 1);
    REQUIRE(engine->step(1));
    CHECK(at({0, 8}) == before);
}
