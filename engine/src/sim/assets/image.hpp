#pragma once

#include <glm/ext/vector_uint4_sized.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace obskur::assets {

// A CPU-side RGBA8 image. Rows run top to bottom, pixels left to right, 4 bytes per pixel.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> pixels;

    Image() = default;
    // A width × height image filled with fill.
    Image(int w, int h, glm::u8vec4 fill = {0, 0, 0, 0});

    bool empty() const { return width <= 0 || height <= 0; }
    glm::u8vec4 at(int x, int y) const;
    void set(int x, int y, glm::u8vec4 color);

    friend bool operator==(const Image&, const Image&) = default;
};

// The binary alpha rule (ARCHITECTURE.md §9.6): a texel with alpha < 0.5 is transparent and is
// discarded; one with alpha ≥ 0.5 (128 of 255 and up) is opaque and keeps its full colour. The
// quad shader, the atlas's picking masks and the CPU references in the tests all use it.
inline constexpr std::uint8_t kAlphaCutoff = 128;
constexpr bool isOpaque(glm::u8vec4 texel) {
    return texel.a >= kAlphaCutoff;
}

// The placeholder for an image that failed to load (§13.3): a 16×16 checker of 4×4 magenta and
// black squares, fully opaque, impossible to mistake for art.
Image placeholderImage();

// Decodes PNG bytes into RGBA8 (any PNG colour type is expanded). `name` labels log messages.
// Returns nullopt and logs the reason when the bytes are not a PNG it can decode.
std::optional<Image> decodePng(std::span<const std::uint8_t> bytes, std::string_view name);

// Decodes a PNG file into RGBA8 (any PNG colour type is expanded). Returns nullopt and logs
// the reason if the file cannot be read or decoded.
std::optional<Image> loadPng(const std::filesystem::path& path);

// Encodes an RGBA8 PNG in memory. The bytes depend only on the pixels (stb_image_write, the
// same code on every platform). Returns nullopt and logs if the image is invalid.
std::optional<std::vector<std::uint8_t>> encodePng(const Image& image);

// Writes bytes to a file, creating parent directories as needed. Returns false and logs on
// failure.
bool writeFile(std::span<const std::uint8_t> bytes, const std::filesystem::path& path);

// Encodes an RGBA8 PNG, creating parent directories as needed. The output depends only on
// the pixels, so the same image always gives the same bytes. Returns false and logs on failure.
bool savePng(const Image& image, const std::filesystem::path& path);

} // namespace obskur::assets
