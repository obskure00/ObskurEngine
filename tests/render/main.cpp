// The doctest runner for obskur_render_tests. SDL video is initialised lazily by the first test
// that needs a window (render_fixture.hpp), so listing the tests needs no display.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "gfx/texture_memory.hpp"
#include <SDL3/SDL.h>

int main(int argc, char** argv) {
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
