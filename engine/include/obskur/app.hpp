#pragma once

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace obskur {

class Engine;

struct WindowDesc {
    int width = 1280;
    int height = 720;
};

// How the low-resolution target reaches the window (ARCHITECTURE.md §9.12).
enum class ScaleMode : std::uint8_t {
    IntegerLetterbox, // the largest integer scale that fits; W×H fixed; black bars around it
    IntegerExpand,    // the same integer scale, with W×H grown so the window is filled (default)
    Fit,              // the largest non-integer scale that fits, through a sharp-bilinear filter
};

// How the camera meets the pixel grid (ARCHITECTURE.md §4.7).
enum class CameraMode : std::uint8_t {
    Pixel,  // snap to whole target pixels: crisp, scrolls in whole art pixels (default)
    Smooth, // render (W+2)×(H+2) at floor(cam) and shift by frac(cam) in the upscale pass
};

struct RenderDesc {
    // The low-resolution target: 1 art texel = 1 target pixel (§3). integer-expand may grow it
    // to fill the window; it never shrinks below this. The default is the reference picture's
    // 240×135 (§1.2): 8× at 1080p, 16× at 2160p.
    glm::ivec2 resolution{240, 135};
    ScaleMode scaleMode = ScaleMode::IntegerExpand;
    CameraMode cameraMode = CameraMode::Pixel;
    // Edge of the atlas pages in texels (§9.4). Tests use small pages to cover several layers.
    int atlasPageSize = 2048;
    // The world's height bounds zMin, zMax in world pixels (§4.3): the depth range of each frame
    // covers every surface between them.
    glm::vec2 heightRange{-64.0f, 512.0f};
    // Projected world units across the base viewport. Zero keeps one art texel per viewport pixel.
    int worldViewWidth = 0;
    // Native sprite and tile texels per projected world unit. Pivots use texels.
    int artPixelsPerUnit = 1;
};

// Asset loading (ARCHITECTURE.md §13.3).
struct AssetDesc {
    // Loose folders mounted into the virtual file system, in order: later folders override
    // earlier ones file by file. Relative folders are taken from the working directory.
    std::vector<std::string> folders{};
    // Decoding threads; negative picks a default for the machine, 0 decodes on the main thread.
    int workers = -1;
    // Hot reload in development builds (OBSKUR_EDITOR): poll file modification times every
    // pollSeconds and reload what changed (§13.3). Release builds never poll.
    bool hotReload = true;
    double pollSeconds = 0.5;
};

struct AppDesc {
    const char* title = "ObskurEngine";
    WindowDesc window{};
    glm::vec4 clearColor{0.0f, 0.0f, 0.0f, 1.0f};
    RenderDesc render{};
    AssetDesc assets{};
    // Called once after the engine (window, GL context, atlas) exists and before the first
    // frame. Games set up their content and hooks here until scenes arrive (§7). Optional.
    std::function<void(Engine&)> start{};
    // Set after logging an error in obskurMain to exit before creating a window.
    bool startupFailed = false;
};

} // namespace obskur

// Implemented by the game. Called once at startup with the command line
// arguments that the engine did not consume.
obskur::AppDesc obskurMain(std::span<char*> args);
