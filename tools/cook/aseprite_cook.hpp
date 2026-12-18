#pragma once

// `obskur_cook aseprite` (ARCHITECTURE.md §13.2, roadmap M4.3): exports .aseprite files through
// the Aseprite command line into the PNG + JSON the engine reads (anim::SpriteSheet). The outputs
// sit next to the source and are committed, so nobody else needs Aseprite.
//
// For hero.aseprite it writes:
//   hero.png + hero.json   every layer except the material layers, as a horizontal strip, with
//                          json-array frames, tags, slices and layers;
//   hero@normal.png, hero@emissive.png, hero@depth.png
//   hero@occlusion.png, hero@roughness.png, hero@specular.png (preview only)
//                          one sheet per material layer the file has, in the same layout.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::cook {

// The material layers (§13.2), in export order.
inline constexpr std::string_view kMaterialLayers[] = {"@normal",    "@emissive",  "@depth",
                                                       "@occlusion", "@roughness", "@specular"};

// One run of the Aseprite CLI: its arguments (without the executable) and the file it writes.
struct AsepriteRun {
    std::vector<std::string> args;
    std::string output; // the sheet's file name, relative to the source's folder
};

// The arguments of the layer listing (`-b --list-layers <file>`), whose standard output names
// one layer per line.
std::vector<std::string> listLayersArgs(std::string_view sourceName);
// Layer names from that output: one per line, surrounding whitespace and blank lines dropped.
std::vector<std::string> parseLayerList(std::string_view output);

// The runs for a source file (by its file name; runs happen in its folder, so the JSON names
// the PNG without a folder) given its layers: the albedo sheet and data first, then one sheet per
// material layer present.
std::vector<AsepriteRun> asepriteRuns(std::string_view sourceName,
                                      const std::vector<std::string>& layers);

// Quotes one argument for the platform's shell (std::system): POSIX single quotes, or Windows
// double quotes.
std::string shellQuote(std::string_view arg);
// A whole command line: the quoted executable and arguments, with stdout redirected to
// `stdoutFile` when it is not empty.
std::string commandLine(std::string_view executable, const std::vector<std::string>& args,
                        const std::filesystem::path& stdoutFile = {});

struct CookOptions {
    std::string aseprite = "aseprite"; // the executable, found on PATH unless a path is given
    // Export into a temporary folder and compare with the committed files instead of writing.
    bool check = false;
};

// Exports one .aseprite file. Returns false (and logs) when Aseprite fails, or in check mode
// when an output differs from the committed one.
bool cookAseprite(const std::filesystem::path& source, const CookOptions& options);

// Every .aseprite / .ase file under a folder (recursively), sorted; a file is returned as is.
std::vector<std::filesystem::path> findAsepriteFiles(const std::filesystem::path& path);

} // namespace obskur::cook
