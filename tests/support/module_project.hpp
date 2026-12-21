#pragma once

#include <filesystem>

namespace obskur::test {
// Cook and the player must see the same real files. Only the final game.json
// overrides River. Each suite supplies a fresh, private test directory.
inline void stageModuleProject(const std::filesystem::path& src,
                               const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    fs::create_directories(root);
    fs::copy(src / "games/river", root, fs::copy_options::recursive);
    fs::create_directories(root / "data");
    fs::copy(src / "games/sample/data/stats", root / "data/stats", fs::copy_options::recursive);
    for (auto folder : {"crafting", "skills", "modules"})
        fs::copy(src / "tests/fixtures" / folder, root,
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing);
}
} // namespace obskur::test
