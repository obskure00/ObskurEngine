#include "platform/window.hpp"

#include "core/log.hpp"

#include <SDL3/SDL.h>

namespace obskur::platform {

struct Window::Impl {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;

    ~Impl() {
        if (context) SDL_GL_DestroyContext(context);
        if (window) SDL_DestroyWindow(window);
    }
};

Window::Window(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Window::~Window() = default;

std::unique_ptr<Window> Window::create(const WindowCreateInfo& info) {
    // OpenGL 3.3 core (D3). Forward-compatible is required on macOS and harmless elsewhere.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    int contextFlags = SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG;
    if (info.debugContext) contextFlags |= SDL_GL_CONTEXT_DEBUG_FLAG;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, contextFlags);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);   // the renderer owns its depth targets
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);

    SDL_WindowFlags flags =
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (info.hidden) flags |= SDL_WINDOW_HIDDEN;

    auto impl = std::make_unique<Impl>();
    impl->window = SDL_CreateWindow(info.title, info.width, info.height, flags);
    if (!impl->window) {
        log::error("SDL_CreateWindow failed: {}", SDL_GetError());
        return nullptr;
    }

    impl->context = SDL_GL_CreateContext(impl->window);
    if (!impl->context) {
        log::error("SDL_GL_CreateContext (OpenGL 3.3 core) failed: {}", SDL_GetError());
        return nullptr;
    }
    if (!SDL_GL_MakeCurrent(impl->window, impl->context)) {
        log::error("SDL_GL_MakeCurrent failed: {}", SDL_GetError());
        return nullptr;
    }
    auto window = std::unique_ptr<Window>(new Window(std::move(impl)));
    window->setVsync(info.vsync);
    return window;
}

void Window::setFullscreen(bool fullscreen) {
    if (!SDL_SetWindowFullscreen(impl_->window, fullscreen)) {
        log::warn("fullscreen {}: {}", fullscreen ? "on" : "off", SDL_GetError());
    }
}

bool Window::fullscreen() const {
    return (SDL_GetWindowFlags(impl_->window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void Window::setVsync(bool vsync) {
    // On Windows, adaptive WGL swaps can alternate between an immediate
    // return and a two-refresh wait for seconds after fullscreen focus changes.
    // Request an ordinary synchronized swap on both startup and settings changes.
#if !defined(SDL_PLATFORM_WINDOWS)
    if (vsync && SDL_GL_SetSwapInterval(-1)) return;
#endif
    if (!SDL_GL_SetSwapInterval(vsync ? 1 : 0))
        log::warn("Could not switch vsync {}: {}", vsync ? "on" : "off", SDL_GetError());
}

std::string prefPath(const char* org, const char* app) {
    char* path = SDL_GetPrefPath(org, app);
    if (path == nullptr) return {};
    std::string out(path);
    SDL_free(path);
    return out;
}

glm::ivec2 Window::pixelSize() const {
    glm::ivec2 size{0, 0};
    SDL_GetWindowSizeInPixels(impl_->window, &size.x, &size.y);
    return size;
}

std::optional<glm::vec2> Window::mousePixel() const {
    if (SDL_GetMouseFocus() != impl_->window) return std::nullopt;
    float x = 0.0f, y = 0.0f;
    SDL_GetMouseState(&x, &y);
    const float density = SDL_GetWindowPixelDensity(impl_->window);
    return glm::vec2(x, y) * (density > 0.0f ? density : 1.0f);
}

void Window::swap() {
    SDL_GL_SwapWindow(impl_->window);
}

SDL_Window* Window::sdlWindow() const {
    return impl_->window;
}

SDL_GLContextState* Window::glContext() const {
    return impl_->context;
}

namespace {
GlProc loadGlProc(const char* name) {
    return SDL_GL_GetProcAddress(name);
}
} // namespace

GlLoader Window::glLoader() {
    return &loadGlProc;
}

} // namespace obskur::platform
