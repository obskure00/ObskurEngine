#include "sim/assets/image.hpp"

#include "core/log.hpp"

#include <cstddef>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>

// stb does all file access through our own streams, so std::filesystem paths work on every
// platform (including non-ASCII paths on Windows) and no C stdio is compiled in.
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_FAILURE_USERMSG
#define STB_IMAGE_IMPLEMENTATION
// MinGW-w64 GCC flags a false positive inside stb's PNG decoder (tc16 "may be used
// uninitialized"; it is only read for 16-bit images, after being set). Silence it for stb only.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include <stb_image.h>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace obskur::assets {
namespace {

std::size_t offset(int width, int x, int y) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
            static_cast<std::size_t>(x)) *
           4;
}

void appendBytes(void* context, void* data, int size) {
    auto& out = *static_cast<std::vector<std::uint8_t>*>(context);
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

} // namespace

Image::Image(int w, int h, glm::u8vec4 fill) : width(w), height(h) {
    pixels.resize(offset(w, 0, h));
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        pixels[i + 0] = fill.r;
        pixels[i + 1] = fill.g;
        pixels[i + 2] = fill.b;
        pixels[i + 3] = fill.a;
    }
}

glm::u8vec4 Image::at(int x, int y) const {
    const std::size_t i = offset(width, x, y);
    return {pixels[i + 0], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

void Image::set(int x, int y, glm::u8vec4 color) {
    const std::size_t i = offset(width, x, y);
    pixels[i + 0] = color.r;
    pixels[i + 1] = color.g;
    pixels[i + 2] = color.b;
    pixels[i + 3] = color.a;
}

Image placeholderImage() {
    Image image(16, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool magenta = ((x / 4) + (y / 4)) % 2 == 0;
            image.set(x, y, magenta ? glm::u8vec4{255, 0, 255, 255} : glm::u8vec4{0, 0, 0, 255});
        }
    }
    return image;
}

std::optional<Image> decodePng(std::span<const std::uint8_t> bytes, std::string_view name) {
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        log::error("{} is too large", name);
        return std::nullopt;
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    stbi_uc* data = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h,
                                          &channels, STBI_rgb_alpha);
    if (!data) {
        log::error("cannot decode {}: {}", name, stbi_failure_reason());
        return std::nullopt;
    }
    Image image;
    image.width = w;
    image.height = h;
    image.pixels.assign(data, data + offset(w, 0, h));
    stbi_image_free(data);
    return image;
}

std::optional<Image> loadPng(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        log::error("cannot open {}", path.string());
        return std::nullopt;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return decodePng(bytes, path.string());
}

std::optional<std::vector<std::uint8_t>> encodePng(const Image& image) {
    if (image.empty() || image.pixels.size() != offset(image.width, 0, image.height)) {
        log::error("cannot encode an invalid {}x{} image", image.width, image.height);
        return std::nullopt;
    }
    std::vector<std::uint8_t> png;
    if (!stbi_write_png_to_func(&appendBytes, &png, image.width, image.height, 4,
                                image.pixels.data(), image.width * 4)) {
        log::error("cannot encode a {}x{} image", image.width, image.height);
        return std::nullopt;
    }
    return png;
}

bool savePng(const Image& image, const std::filesystem::path& path) {
    const auto png = encodePng(image);
    if (!png) {
        log::error("cannot save {}", path.string());
        return false;
    }
    return writeFile(*png, path);
}

bool writeFile(std::span<const std::uint8_t> bytes, const std::filesystem::path& path) {
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file || !file.write(reinterpret_cast<const char*>(bytes.data()),
                             static_cast<std::streamsize>(bytes.size()))) {
        log::error("cannot write {}", path.string());
        return false;
    }
    return true;
}

} // namespace obskur::assets
