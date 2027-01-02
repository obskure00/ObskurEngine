// The doctest runner for obskur_render_tests. SDL video is initialised lazily by the first test
// that needs a window (render_fixture.hpp), so listing the tests needs no display.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "gfx/capture_info.hpp"
#include "gfx/texture_memory.hpp"
#include "support/golden.hpp"
#include <SDL3/SDL.h>

namespace {

std::string_view goldenProfile() {
#ifdef _WIN32
    if (SDL_GL_GetCurrentContext()) {
        const auto info = obskur::gfx::captureInfo();
        if (info.vendor == "NVIDIA Corporation" &&
            info.renderer == "NVIDIA GeForce RTX 5080/PCIe/SSE2" &&
            info.version == "3.3.0 NVIDIA 621.40")
            return "rtx5080-621.40";
    }
#endif
    return {};
}

} // namespace

int main(int argc, char** argv) {
    obskur::test::setGoldenProfileDetector(goldenProfile);
    if (!obskur::gfx::setTextureTracking(true)) return 1;
    doctest::Context context(argc, argv);
    const int result = context.run();
    if (!obskur::gfx::textureMemory().live.empty()) {
        SDL_Log("Engine textures still live after render tests");
        SDL_Quit();
        return 1;
    }
    SDL_Quit(); // safe when SDL was never initialised
    return result;
}
