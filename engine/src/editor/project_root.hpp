#pragma once
#include "sim/assets/vfs.hpp"
namespace obskur::editor {
inline std::filesystem::path projectRoot(const assets::Vfs* files) {
    if (!files) return {};
    const auto& mounts = files->mounts();
    for (auto it = mounts.rbegin(); it != mounts.rend(); ++it) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(*it / "game.json", ec)) return *it;
    }
    return {};
}

} // namespace obskur::editor
