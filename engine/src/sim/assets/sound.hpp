#pragma once

// Sound files (ARCHITECTURE.md §11, §13; roadmap M9.1): the encoded bytes of a WAV, FLAC, MP3
// or OGG file, read through the VFS like every asset. The simulation never decodes them; the
// audio module (obskur_audio) streams them through miniaudio's decoders.

#include "sim/assets/asset_manager.hpp"

#include <cstdint>
#include <vector>

namespace obskur::assets {

struct SoundFile {
    std::vector<std::uint8_t> bytes; // the file as stored; empty for the placeholder (silence)
};

// True for the extensions SoundFile loads (.wav, .flac, .mp3, .ogg; case-insensitive).
bool isSoundPath(std::string_view path);

template <>
struct AssetTraits<SoundFile> {
    static constexpr const char* kName = "sound";
    static std::optional<SoundFile> decode(LoadContext& ctx);
    static SoundFile placeholder() { return {}; }
};

} // namespace obskur::assets
