#include "sim/assets/sound.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace obskur::assets {

bool isSoundPath(std::string_view path) {
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos) return false;
    std::string ext(path.substr(dot + 1));
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    constexpr std::array<std::string_view, 4> kExtensions{"wav", "flac", "mp3", "ogg"};
    return std::find(kExtensions.begin(), kExtensions.end(), ext) != kExtensions.end();
}

std::optional<SoundFile> AssetTraits<SoundFile>::decode(LoadContext& ctx) {
    if (ctx.bytes.empty()) return std::nullopt;
    return SoundFile{std::vector<std::uint8_t>(ctx.bytes.begin(), ctx.bytes.end())};
}

} // namespace obskur::assets
