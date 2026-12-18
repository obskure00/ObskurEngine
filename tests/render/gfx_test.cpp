// The gfx RAII layer (roadmap M1.1, ARCHITECTURE.md §6.4): GL object handles, the state cache,
// KHR_debug output and programs built from preprocessed shaders, on a real GL 3.3 core context.

#include "render_fixture.hpp"

#include "gfx/buffer.hpp"
#include "gfx/debug.hpp"
#include "gfx/device.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/handle.hpp"
#include "gfx/program.hpp"
#include "gfx/shader_preprocessor.hpp"
#include "gfx/state.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"

#include <doctest/doctest.h>

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace gfx = obskur::gfx;
using gfx::ObjectKind;
using obskur::test::makeRenderEngine;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::vec4 kBlue{51.0f / 255, 102.0f / 255, 204.0f / 255, 1.0f};

constexpr std::array kAllKinds{ObjectKind::Buffer,  ObjectKind::VertexArray,
                               ObjectKind::Texture, ObjectKind::Framebuffer,
                               ObjectKind::Shader,  ObjectKind::Program};

std::array<std::size_t, gfx::kObjectKindCount> liveCounts() {
    std::array<std::size_t, gfx::kObjectKindCount> counts{};
    for (ObjectKind kind : kAllKinds) {
        counts[static_cast<std::size_t>(kind)] = gfx::liveObjectCount(kind);
    }
    return counts;
}

// A small shader tree: a pass that includes a shared function with a variant switch.
const std::map<std::string, std::string> kShaderFiles{
    {"common/shade.glsl", "#pragma once\n"
                          "vec4 shade(vec4 c) {\n"
                          "#ifdef INVERT\n"
                          "    return vec4(1.0 - c.rgb, c.a);\n"
                          "#else\n"
                          "    return c;\n"
                          "#endif\n"
                          "}\n"},
    {"passes/fill.vert", "layout(location = 0) in vec2 aPos;\n"
                         "void main() { gl_Position = vec4(aPos, 0.0, 1.0); }\n"},
    {"passes/fill.frag", "#include \"common/shade.glsl\"\n"
                         "uniform vec4 uColor;\n"
                         "layout(location = 0) out vec4 oColor;\n"
                         "void main() { oColor = shade(uColor); }\n"},
    {"common/broken.glsl", "vec4 shade(vec4 c) {\n    return c +;\n}\n"},
    {"passes/broken.frag", "#include \"common/broken.glsl\"\n"
                           "layout(location = 0) out vec4 oColor;\n"
                           "void main() { oColor = shade(vec4(1.0)); }\n"},
};

gfx::PreprocessedShader preprocess(const std::string& path, gfx::ShaderStage stage,
                                   std::vector<gfx::ShaderDefine> defines = {}) {
    const gfx::ShaderLoader load = [](std::string_view p) -> std::optional<std::string> {
        const auto it = kShaderFiles.find(std::string(p));
        if (it == kShaderFiles.end()) return std::nullopt;
        return it->second;
    };
    auto result =
        gfx::preprocessShader(path, load, {.stage = stage, .defines = std::move(defines)});
    REQUIRE_MESSAGE(result.ok(), result.error);
    return std::move(*result.shader);
}

std::optional<gfx::Program> buildFill(std::vector<gfx::ShaderDefine> defines, std::string* error) {
    const auto vs = preprocess("passes/fill.vert", gfx::ShaderStage::Vertex, defines);
    const auto fs = preprocess("passes/fill.frag", gfx::ShaderStage::Fragment, defines);
    return gfx::Program::build("fill", vs, fs, error);
}

} // namespace

TEST_CASE("gfx handles delete each GL object exactly once and transfer ownership on move") {
    auto engine = makeRenderEngine(kDuskViolet);
    const auto before = liveCounts();
    {
        gfx::Buffer a = gfx::Buffer::create(64, nullptr, gfx::BufferUsage::Static, "a");
        REQUIRE(a);
        CHECK(a.size() == 64);
        CHECK(gfx::liveObjectCount(ObjectKind::Buffer) ==
              before[static_cast<std::size_t>(ObjectKind::Buffer)] + 1);

        const std::uint32_t id = a.id();
        gfx::Buffer b = std::move(a);
        CHECK_FALSE(a); // NOLINT(bugprone-use-after-move): moved-from handles are empty
        CHECK(b.id() == id);
        CHECK(gfx::liveObjectCount(ObjectKind::Buffer) ==
              before[static_cast<std::size_t>(ObjectKind::Buffer)] + 1);

        gfx::Texture t = gfx::Texture::create2D({.size = {4, 4}, .label = "t"});
        gfx::Framebuffer f = gfx::Framebuffer::create("f");
        gfx::VertexArray v = gfx::VertexArray::create("v");
        CHECK(gfx::liveObjectCount(ObjectKind::Texture) ==
              before[static_cast<std::size_t>(ObjectKind::Texture)] + 1);
        b = gfx::Buffer::create(16, nullptr, gfx::BufferUsage::Dynamic); // deletes the old one
        CHECK(gfx::liveObjectCount(ObjectKind::Buffer) ==
              before[static_cast<std::size_t>(ObjectKind::Buffer)] + 1);
    }
    CHECK(liveCounts() == before);
}

TEST_CASE("an offscreen target renders a preprocessed program with an include and a variant") {
    auto engine = makeRenderEngine(kDuskViolet);
    REQUIRE(engine->step(1)); // the frame's own targets (G-buffer, M5.1) exist before counting
    gfx::resetDebugCounters();
    const auto before = liveCounts();
    {
        constexpr glm::ivec2 kSize{64, 32};
        gfx::Texture color = gfx::Texture::create2D({.size = kSize, .label = "test color"});
        gfx::Framebuffer target = gfx::Framebuffer::create("test target");
        target.attachColor(0, color);
        REQUIRE_MESSAGE(target.complete(), target.incompleteReason());

        // Two triangles covering the left half of clip space.
        constexpr std::array<float, 12> kLeftHalf{-1, -1, 0, -1, 0, 1, -1, -1, 0, 1, -1, 1};
        gfx::Buffer vertices = gfx::Buffer::create(std::span<const float>(kLeftHalf),
                                                   gfx::BufferUsage::Static, "left half");
        gfx::VertexArray vao = gfx::VertexArray::create("left half");
        vao.setAttribute(vertices, {.location = 0, .components = 2, .type = gfx::AttribType::F32});

        const auto render = [&](const gfx::Program& program) {
            target.bind();
            gfx::setViewport(kSize);
            gfx::clear({0.0f, 0.0f, 0.0f, 1.0f});
            program.setVec4("uColor", kBlue);
            gfx::draw(vao, gfx::Primitive::Triangles, 0, 6);
            return gfx::readImage(kSize);
        };

        std::string error;
        const auto plain = buildFill({}, &error);
        REQUIRE_MESSAGE(plain.has_value(), error);
        const obskur::assets::Image a = render(*plain);
        CHECK(a.at(0, 0) == glm::u8vec4(51, 102, 204, 255));
        CHECK(a.at(31, 31) == glm::u8vec4(51, 102, 204, 255));
        CHECK(a.at(32, 0) == glm::u8vec4(0, 0, 0, 255));
        CHECK(a.at(63, 31) == glm::u8vec4(0, 0, 0, 255));

        const auto inverted = buildFill({{"INVERT", ""}}, &error);
        REQUIRE_MESSAGE(inverted.has_value(), error);
        const obskur::assets::Image b = render(*inverted);
        CHECK(b.at(10, 10) == glm::u8vec4(204, 153, 51, 255));
        CHECK(b.at(40, 10) == glm::u8vec4(0, 0, 0, 255));

        // The window's framebuffer was not touched.
        gfx::bindDefaultFramebuffer();
        REQUIRE(engine->step(1));
        CHECK(engine->lastFrame().at(0, 0) == glm::u8vec4(28, 23, 41, 255));
    }
    CHECK(liveCounts() == before);
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("shader errors name the source files and leak no GL objects") {
    auto engine = makeRenderEngine(kDuskViolet);
    gfx::resetDebugCounters();
    const auto before = liveCounts();

    const auto vs = preprocess("passes/fill.vert", gfx::ShaderStage::Vertex);
    const auto fs = preprocess("passes/broken.frag", gfx::ShaderStage::Fragment);
    std::string error;
    const auto program = gfx::Program::build("broken", vs, fs, &error);
    CHECK_FALSE(program.has_value());
    MESSAGE(error);
    CHECK(error.find("broken fragment shader failed to compile") != std::string::npos);
    CHECK(error.find("source 0 = passes/broken.frag") != std::string::npos);
    CHECK(error.find("source 1 = common/broken.glsl") != std::string::npos);
    CHECK(liveCounts() == before);
    // Reported through the build result, not counted as a GL error.
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("the state cache skips redundant changes and re-issues them after invalidate") {
    auto engine = makeRenderEngine(kDuskViolet);
    namespace state = gfx::state;

    state::setBlend(gfx::BlendMode::Alpha);
    state::setViewport({.pos = {0, 0}, .size = {16, 16}});
    state::resetCounters();

    state::setBlend(gfx::BlendMode::Alpha);
    state::setViewport({.pos = {0, 0}, .size = {16, 16}});
    CHECK(state::counters().issued == 0);
    CHECK(state::counters().skipped == 2);

    state::setBlend(gfx::BlendMode::Off);
    CHECK(state::counters().issued == 1);

    state::invalidate();
    state::setBlend(gfx::BlendMode::Off);
    state::setViewport({.pos = {0, 0}, .size = {16, 16}});
    CHECK(state::counters().issued == 3);
    CHECK(state::counters().skipped == 2);

    // A deleted object is forgotten, so a new object with a reused name still gets bound.
    gfx::VertexArray a = gfx::VertexArray::create();
    const std::uint32_t id = a.id();
    a = {};
    gfx::VertexArray b = gfx::VertexArray::create();
    if (b.id() == id) MESSAGE("the driver reused the vertex array name");
    state::resetCounters();
    state::bindVertexArray(b.id());
    CHECK(state::counters().skipped == 1); // create() bound it already
}

TEST_CASE("KHR_debug output reports messages and labels objects in debug builds") {
    auto engine = makeRenderEngine(kDuskViolet);
    if constexpr (gfx::kGlDebugBuild) {
#if defined(__linux__)
        // Mesa (llvmpipe in CI) exposes KHR_debug on 3.3 core contexts.
        REQUIRE(gfx::debugOutputEnabled());
#endif
        if (!gfx::debugOutputEnabled()) {
            MESSAGE("this context has no KHR_debug; skipped");
            return;
        }
        gfx::resetDebugCounters();
        gfx::insertDebugMessage("gfx test marker", false);
        CHECK(gfx::debugCounters().messages == 1);
        CHECK(gfx::debugCounters().errors == 0);
        gfx::insertDebugMessage("deliberate test error (expected in this log)", true);
        CHECK(gfx::debugCounters().errors == 1);
        gfx::resetDebugCounters();

        {
            const gfx::DebugGroup group("labels");
            const gfx::Buffer buffer =
                gfx::Buffer::create(4, nullptr, gfx::BufferUsage::Static, "label buffer");
            const gfx::Texture texture = gfx::Texture::create2D({.size = {1, 1}, .label = "tex"});
            const gfx::Framebuffer fb = gfx::Framebuffer::create("fbo");
            const gfx::VertexArray vao = gfx::VertexArray::create("vao");
            std::string error;
            const auto program = buildFill({}, &error);
            REQUIRE(program.has_value());
            CHECK(gfx::objectLabel(ObjectKind::Buffer, buffer.id()) == "label buffer");
            CHECK(gfx::objectLabel(ObjectKind::Texture, texture.id()) == "tex");
            CHECK(gfx::objectLabel(ObjectKind::Framebuffer, fb.id()) == "fbo");
            CHECK(gfx::objectLabel(ObjectKind::VertexArray, vao.id()) == "vao");
            CHECK(gfx::objectLabel(ObjectKind::Program, program->id()) == "fill");
        }
        CHECK(gfx::debugCounters().errors == 0);
    } else {
        // Release builds compile the debug layer out: nothing is installed or labelled.
        CHECK_FALSE(gfx::debugOutputEnabled());
        const gfx::Buffer buffer = gfx::Buffer::create(4, nullptr, gfx::BufferUsage::Static, "b");
        CHECK(gfx::objectLabel(ObjectKind::Buffer, buffer.id()).empty());
    }
}

TEST_CASE("engine frames, with the overlay in dev builds, raise no GL errors") {
    auto engine = makeRenderEngine(kDuskViolet);
    gfx::resetDebugCounters();
    engine->debugRects().push_back({.pos = {4, 4}, .size = {8, 8}, .color = kBlue});
    engine->setOverlayVisible(true);
    for (int i = 0; i < 3; ++i) REQUIRE(engine->step(1));
    engine->setOverlayVisible(false);
    REQUIRE(engine->step(1));
    CHECK(gfx::debugCounters().errors == 0);
    CHECK(gfx::debugCounters().warnings == 0);
    // The clear went through the state cache.
    CHECK(gfx::state::counters().issued + gfx::state::counters().skipped > 0);
}

TEST_CASE("texture memory counts all formats, moves, replacement and teardown") {
    using F = gfx::TextureFormat;
    using G = gfx::TextureGroup;
    const auto& memory = gfx::textureMemory();
    REQUIRE(memory.enabled);
    REQUIRE(memory.live.empty());
    {
        auto engine = makeRenderEngine(kDuskViolet);
        REQUIRE_FALSE(gfx::setTextureTracking(false));
        CHECK(gfx::setTextureTracking(true));
        const auto initial = memory.current;
        const auto groups = memory.byGroup;
        const auto count = memory.live.size();
        REQUIRE(count == gfx::liveObjectCount(ObjectKind::Texture));
        const std::pair<F, int> formats[] = {{F::R8, 1},       {F::RGBA8, 4}, {F::Depth24, 4},
                                             {F::Depth32F, 4}, {F::R32F, 4},  {F::RG16F, 4},
                                             {F::RGBA16F, 8}};
        for (auto [format, bpp] : formats) {
            gfx::resetTexturePeak();
            auto tex = gfx::Texture::create2D(
                {.size = {7, 5}, .format = format, .label = "test", .group = G::Output});
            const auto bytes = 35u * static_cast<std::uint64_t>(bpp);
            CHECK(memory.current == initial + bytes);
            CHECK(memory.peak == memory.current);
            const auto id = tex.id();
            auto owner = std::move(tex);
            CHECK(memory.live.size() == count + 1);
            REQUIRE(memory.live.contains(id));
            CHECK(memory.live.at(id).extent == glm::ivec3(7, 5, 1));
            CHECK(memory.live.at(id).bytes == bytes);
            CHECK(memory.live.at(id).label == "test");
            CHECK(memory.live.at(id).group == G::Output);
            owner = gfx::Texture::create2D({.size = {1, 1}, .label = "replacement"});
            CHECK_FALSE(memory.live.contains(id));
            CHECK(memory.current == initial + 4);
            CHECK(memory.peak == initial + bytes + 4);
            gfx::resetTexturePeak();
            CHECK(memory.peak == memory.current);
        }
        CHECK(memory.current == initial);
        CHECK(memory.byGroup == groups);
        auto lut = gfx::Texture3D::create({.size = {3, 4, 5}, .label = "lut", .group = G::Palette});
        CHECK(memory.current == initial + 240);
        CHECK(memory.live.at(lut.id()).extent == glm::ivec3(3, 4, 5));
    }
    CHECK(memory.live.empty());
    CHECK(memory.current == 0);
    for (auto bytes : memory.byGroup) CHECK(bytes == 0);
}

TEST_CASE("texture memory can be disabled between contexts") {
    REQUIRE(gfx::setTextureTracking(false));
    {
        auto engine = makeRenderEngine(kDuskViolet);
        CHECK_FALSE(gfx::textureMemory().enabled);
        CHECK_FALSE(gfx::setTextureTracking(true));
        CHECK(gfx::textureMemory().live.empty());
        CHECK(gfx::textureMemory().current == 0);
        CHECK(gfx::textureMemory().peak == 0);
    }
    REQUIRE(gfx::setTextureTracking(true));
}
