#pragma once

#include <glm/vec4.hpp>

#include <span>

namespace obskur {

struct WindowDesc {
    int width = 1280;
    int height = 720;
};

struct AppDesc {
    const char* title = "ObskurEngine";
    WindowDesc window{};
    glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
};

} // namespace obskur

// Implemented by the game. Called once at startup with the command line
// arguments that the engine did not consume.
obskur::AppDesc obskurMain(std::span<char*> args);
