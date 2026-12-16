// obskur_cook: the content pipeline's command-line tool (ARCHITECTURE.md §13, §16.3).
//
//   obskur_cook aseprite [--aseprite PATH] [--check] <file.aseprite | folder>...
//       Exports Aseprite files to the committed PNG + JSON (§13.2). --check exports into a
//       temporary folder and fails if any committed output differs.
//
//   obskur_cook tiled-project [--check] <out.tiled-project>
//       Writes the Tiled project whose custom property types come from the engine's reflection
//       (§13.1). --check fails if the file differs from what would be written.
//
//   obskur_cook strings [--out DIR] [--scan DIR]... [--strict] <file.csv | folder>...
//       Checks string tables (§15.13): table problems, empty cells per locale, keys referred to
//       under the --scan folders that no table has (missing) and keys nothing refers to
//       (unused). --out writes one cooked <locale>.json per locale. Fails on table problems and
//       missing keys; --strict also on empty cells.

#include "core/log.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/tiled_project.hpp"
#include "tools/cook/aseprite_cook.hpp"
#include "tools/cook/strings_cook.hpp"

#include <fstream>
#include <iterator>

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

int usage() {
    std::fprintf(stderr, "usage: obskur_cook aseprite [--aseprite PATH] [--check] "
                         "<file.aseprite | folder>...\n"
                         "       obskur_cook tiled-project [--check] <out.tiled-project>\n"
                         "       obskur_cook strings [--out DIR] [--scan DIR]... [--strict] "
                         "<file.csv | folder>...\n");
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

int tiledProject(int argc, char** argv) {
    bool check = false;
    std::string out;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--check") {
            check = true;
        } else if (arg.starts_with("--") || !out.empty()) {
            return usage();
        } else {
            out = arg;
        }
    }
    if (out.empty()) return usage();
    obskur::scene::registerEngineTypes();
    const std::string text = obskur::scene::tiledProjectJson();
    if (check) {
        std::ifstream in(out, std::ios::binary);
        const std::string existing((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
        if (existing != text) {
            obskur::log::error("cook: {} is out of date (run obskur_cook tiled-project {})", out,
                               out);
            return 1;
        }
        obskur::log::info("cook: {} is up to date", out);
        return 0;
    }
    std::ofstream file(out, std::ios::binary);
    file << text;
    if (!file) {
        obskur::log::error("cook: cannot write {}", out);
        return 1;
    }
    obskur::log::info("cook: wrote {}", out);
    return 0;
}

int strings(int argc, char** argv) {
    std::string out;
    std::vector<std::string> scan;
    std::vector<std::string> inputs;
    bool strict = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--out" && i + 1 < argc) {
            out = argv[++i];
        } else if (arg == "--scan" && i + 1 < argc) {
            scan.emplace_back(argv[++i]);
        } else if (arg == "--strict") {
            strict = true;
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            inputs.emplace_back(arg);
        }
    }
    const auto tables = obskur::cook::findStringTables(inputs);
    if (tables.empty()) {
        obskur::log::error("cook: no string tables (.csv) found");
        return 1;
    }
    obskur::data::Strings table;
    const auto report = obskur::cook::checkStrings(table, tables, scan);
    for (const std::string& issue : report.issues) obskur::log::error("{}", issue);
    std::size_t empty = 0;
    for (const auto& [locale, keys] : report.untranslated) {
        for (const std::string& key : keys) {
            if (strict) {
                obskur::log::error("strings: {} has no text for {}", locale, key);
            } else {
                obskur::log::warn("strings: {} has no text for {}", locale, key);
            }
        }
        empty += keys.size();
    }
    for (const auto& [key, refs] : report.missing) {
        for (const std::string& ref : refs) {
            obskur::log::error("{}: missing string key {}", ref, key);
        }
    }
    for (const std::string& key : report.unused) {
        obskur::log::warn("strings: {} is not used", key);
    }
    if (!out.empty() && !obskur::cook::writeCookedStrings(table, out)) {
        obskur::log::error("cook: cannot write the cooked strings to {}", out);
        return 1;
    }
    obskur::log::info("cook: {} table(s), {} key(s), {} locale(s); {} issue(s), {} empty cell(s), "
                      "{} missing key(s), {} unused{}",
                      tables.size(), table.keys().size(), table.locales().size(),
                      report.issues.size(), empty, report.missing.size(), report.unused.size(),
                      report.scanned ? "" : " (nothing scanned)");
    return report.ok(strict) ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string_view command = argv[1];
    if (command == "aseprite") return aseprite(argc - 2, argv + 2);
    if (command == "tiled-project") return tiledProject(argc - 2, argv + 2);
    if (command == "strings") return strings(argc - 2, argv + 2);
    return usage();
}
