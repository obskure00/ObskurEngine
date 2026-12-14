// obskur_devart: writes the placeholder art (roadmap M1.6, ARCHITECTURE.md §13.3).
//
//   obskur_devart [--seed N] [--out DIR]     generate into DIR (default: assets/devart)
//   obskur_devart [--seed N] --check DIR     regenerate in memory and fail if DIR differs
//
// The committed assets/devart is the output of seed 1; CI and the unit tests check that every
// platform regenerates it byte for byte.

#include "core/log.hpp"
#include "tools/devart/devart.hpp"

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <string_view>

int main(int argc, char** argv) {
    std::uint32_t seed = obskur::devart::kDefaultSeed;
    std::filesystem::path out = "assets/devart";
    bool check = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--seed" && hasValue) {
            const std::string_view v = argv[++i];
            const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), seed);
            if (ec != std::errc{} || end != v.data() + v.size()) {
                obskur::log::error("--seed needs a non-negative integer, got '{}'", v);
                return 2;
            }
        } else if ((arg == "--out" || arg == "--check") && hasValue) {
            check = arg == "--check";
            out = argv[++i];
        } else {
            obskur::log::error("usage: obskur_devart [--seed N] [--out DIR | --check DIR]");
            return 2;
        }
    }

    const auto files = obskur::devart::encode(obskur::devart::generate(seed));
    if (check) {
        const auto differing = obskur::devart::compare(files, out);
        for (const auto& name : differing) {
            obskur::log::error("{} differs from seed {}'s output", (out / name).string(), seed);
        }
        if (!differing.empty()) return 1;
        obskur::log::info("{} matches seed {} ({} files)", out.string(), seed, files.size());
        return 0;
    }
    if (!obskur::devart::write(files, out)) return 1;
    obskur::log::info("wrote {} files for seed {} to {}", files.size(), seed, out.string());
    return 0;
}
