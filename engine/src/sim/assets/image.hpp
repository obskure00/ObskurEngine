#pragma once

#include <glm/ext/vector_uint4_sized.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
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

// Decodes a PNG file into RGBA8 (any PNG colour type is expanded). Returns nullopt and logs
// the reason if the file cannot be read or decoded.
std::optional<Image> loadPng(const std::filesystem::path& path);

// Encodes an RGBA8 PNG, creating parent directories as needed. The output depends only on
// the pixels, so the same image always gives the same bytes. Returns false and logs on failure.
bool savePng(const Image& image, const std::filesystem::path& path);

} // namespace obskur::assets
