#pragma once

#include <glm/vec2.hpp>

#include <memory>
#include <optional>
#include <string>

struct SDL_Window;
struct SDL_GLContextState; // SDL_GLContext is a pointer to this

namespace obskur::platform {

using GlProc = void (*)();
using GlLoader = GlProc (*)(const char* name);

// SDL's per-user writable folder for an application (settings, saves), created if needed and
// ending in a separator; empty if SDL cannot provide one.
std::string prefPath(const char* org, const char* app);

struct WindowCreateInfo {
    const char* title = "ObskurEngine";
    int width = 1280;
    int height = 720;
    bool hidden = false;
    bool vsync = true;
    bool debugContext = false; // request a GL debug context (KHR_debug output, dev builds)
};

// An SDL3 window with an OpenGL 3.3 core context made current on the calling thread.
class Window {
public:
    // Returns nullptr and logs the reason on failure. SDL video must be initialised.
    static std::unique_ptr<Window> create(const WindowCreateInfo& info);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    glm::ivec2 pixelSize() const;
    // The mouse position in window pixels (top-left origin, y down), or nothing when the mouse
    // is not over this window.
    std::optional<glm::vec2> mousePixel() const;
    void swap();
    // Fullscreen desktop mode or a window again.
    void setFullscreen(bool fullscreen);
    bool fullscreen() const;
    // Standard vsync on Windows. Other platforms prefer adaptive when available.
    void setVsync(bool vsync);

    static GlLoader glLoader();

    // The native SDL handles, for code that talks to SDL directly (the ImGui backend).
    SDL_Window* sdlWindow() const;
    SDL_GLContextState* glContext() const;

private:
    struct Impl;
    explicit Window(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace obskur::platform
