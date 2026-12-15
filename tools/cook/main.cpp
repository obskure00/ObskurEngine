// obskur_cook: the content pipeline's command-line tool (ARCHITECTURE.md §13, §16.3).
//
//   obskur_cook aseprite [--aseprite PATH] [--check] <file.aseprite | folder>...
//       Exports Aseprite files to the committed PNG + JSON (§13.2). --check exports into a
//       temporary folder and fails if any committed output differs.

#include "core/log.hpp"
#include "tools/cook/aseprite_cook.hpp"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

int usage() {
    std::fprintf(stderr, "usage: obskur_cook aseprite [--aseprite PATH] [--check] "
                         "<file.aseprite | folder>...\n");
    return 2;
}

int aseprite(int argc, char** argv) {
    obskur::cook::CookOptions options;
    std::vector<std::string> inputs;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--check") {
            options.check = true;
        } else if (arg == "--aseprite" && i + 1 < argc) {
            options.aseprite = argv[++i];
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            inputs.emplace_back(arg);
        }
    }
    if (inputs.empty()) return usage();
    int failures = 0;
    int files = 0;
    for (const std::string& input : inputs) {
        for (const auto& file : obskur::cook::findAsepriteFiles(input)) {
            ++files;
            if (!obskur::cook::cookAseprite(file, options)) ++failures;
        }
    }
    if (files == 0) {
        obskur::log::error("cook: no .aseprite files found");
        return 1;
    }
    obskur::log::info("cook: {} file(s), {} failed", files, failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string_view command = argv[1];
    if (command == "aseprite") return aseprite(argc - 2, argv + 2);
    return usage();
}
