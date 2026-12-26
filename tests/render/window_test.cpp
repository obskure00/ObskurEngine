#include "platform/window.hpp"
#include <SDL3/SDL.h>
#include <doctest/doctest.h>

using obskur::platform::Window;

TEST_CASE("Window applies the same swap policy at creation and when toggling vsync") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    for (bool enabled : {true, false}) {
        auto window = Window::create({.hidden = true, .vsync = enabled});
        REQUIRE(window);
        // Save the startup value before probing whether this display can
        // actually change the swap interval. Some virtual displays cannot.
        int initial = 0;
        if (!SDL_GL_GetSwapInterval(&initial)) continue;
        int observed = 0;
        if (!SDL_GL_SetSwapInterval(0) || !SDL_GL_GetSwapInterval(&observed) || observed != 0 ||
            !SDL_GL_SetSwapInterval(1) || !SDL_GL_GetSwapInterval(&observed) || observed != 1) {
            MESSAGE("Swap control unavailable on this display");
            continue;
        }
        auto check = [](int interval, bool on) {
#if defined(SDL_PLATFORM_WINDOWS)
            CHECK(interval == (on ? 1 : 0));
#else
            if (on)
                CHECK((interval == -1 || interval == 1));
            else
                CHECK(interval == 0);
#endif
        };
        check(initial, enabled);
        for (bool on : {false, true, true, false}) {
            window->setVsync(on);
            int actual = 2;
            REQUIRE(SDL_GL_GetSwapInterval(&actual));
            check(actual, on);
        }
    }
}
