#include <obskur/obskur.hpp>

obskur::AppDesc obskurMain(std::span<char*> /*args*/) {
    return {
        .title = "ObskurEngine sandbox",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f}, // dusk violet
    };
}
