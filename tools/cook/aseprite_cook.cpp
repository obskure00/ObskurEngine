#include "tools/cook/aseprite_cook.hpp"

#include "core/log.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace obskur::cook {
namespace {

std::string stem(std::string_view fileName) {
    const auto dot = fileName.rfind('.');
    return std::string(dot == std::string_view::npos ? fileName : fileName.substr(0, dot));
}

std::optional<std::string> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// Runs a command with `dir` as the working directory. Returns the exit status.
int runIn(const std::filesystem::path& dir, const std::string& command) {
    std::error_code ec;
    const auto previous = std::filesystem::current_path(ec);
    std::filesystem::current_path(dir, ec);
    if (ec) {
        log::error("cook: cannot enter {}", dir.string());
        return -1;
    }
    const int status = std::system(command.c_str());
    std::filesystem::current_path(previous, ec);
    return status;
}

} // namespace

std::vector<std::string> listLayersArgs(std::string_view sourceName) {
    return {"-b", "--list-layers", std::string(sourceName)};
}

std::vector<std::string> parseLayerList(std::string_view output) {
    std::vector<std::string> layers;
    std::size_t start = 0;
    while (start <= output.size()) {
        auto end = output.find('\n', start);
        if (end == std::string_view::npos) end = output.size();
        std::string_view line = output.substr(start, end - start);
        while (!line.empty() &&
               (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (!line.empty()) layers.emplace_back(line);
        start = end + 1;
    }
    return layers;
}

std::vector<AsepriteRun> asepriteRuns(std::string_view sourceName,
                                      const std::vector<std::string>& layers) {
    const std::string base = stem(sourceName);
    std::vector<AsepriteRun> runs;

    AsepriteRun albedo;
    albedo.args = {"-b"};
    for (const std::string_view m : kMaterialLayers) {
        // Preserve the old command line for sheets without preview masks.
        if (m == "@normal" || m == "@emissive" || m == "@depth" ||
            std::find(layers.begin(), layers.end(), m) != layers.end())
            albedo.args.insert(albedo.args.end(), {"--ignore-layer", std::string(m)});
    }
    albedo.output = base + ".png";
    albedo.args.insert(albedo.args.end(),
                       {std::string(sourceName), "--sheet", albedo.output, "--sheet-type",
                        "horizontal", "--data", base + ".json", "--format", "json-array",
                        "--list-tags", "--list-slices", "--list-layers"});
    runs.push_back(std::move(albedo));

    for (const std::string_view m : kMaterialLayers) {
        if (std::find(layers.begin(), layers.end(), m) == layers.end()) continue;
        AsepriteRun run;
        run.output = base + std::string(m) + ".png";
        run.args = {"-b",      "--layer",  std::string(m), std::string(sourceName),
                    "--sheet", run.output, "--sheet-type", "horizontal"};
        runs.push_back(std::move(run));
    }
    return runs;
}

std::string shellQuote(std::string_view arg) {
#if defined(_WIN32)
    std::string out = "\"";
    for (const char c : arg) {
        if (c == '"') out += '\\';
        out += c;
    }
    return out + "\"";
#else
    std::string out = "'";
    for (const char c : arg) {
        if (c == '\'') {
            out += "'\\''";
        } else {
            out += c;
        }
    }
    return out + "'";
#endif
}

std::string commandLine(std::string_view executable, const std::vector<std::string>& args,
                        const std::filesystem::path& stdoutFile) {
    std::string cmd = shellQuote(executable);
    for (const std::string& a : args) cmd += ' ' + shellQuote(a);
    if (!stdoutFile.empty()) cmd += " > " + shellQuote(stdoutFile.string());
#if defined(_WIN32)
    // cmd.exe strips the outer quotes of a line that starts with one: wrap it once more.
    cmd = "\"" + cmd + "\"";
#endif
    return cmd;
}

bool cookAseprite(const std::filesystem::path& source, const CookOptions& options) {
    const std::filesystem::path folder =
        source.has_parent_path() ? source.parent_path() : std::filesystem::path(".");
    const std::string name = source.filename().string();
    std::error_code ec;

    // Check mode exports a copy of the source in a scratch folder.
    std::filesystem::path workDir = folder;
    if (options.check) {
        workDir = std::filesystem::temp_directory_path() / "obskur_cook" / stem(name);
        std::filesystem::remove_all(workDir, ec);
        std::filesystem::create_directories(workDir, ec);
        std::filesystem::copy_file(source, workDir / name,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            log::error("cook: cannot copy {} to {}", source.string(), workDir.string());
            return false;
        }
    }

    const std::filesystem::path layerFile = workDir / (stem(name) + ".layers.txt");
    if (runIn(workDir, commandLine(options.aseprite, listLayersArgs(name), layerFile)) != 0) {
        log::error("cook: '{}' could not list the layers of {}", options.aseprite, name);
        return false;
    }
    const auto listing = readFile(layerFile);
    std::filesystem::remove(layerFile, ec);
    const auto layers = parseLayerList(listing.value_or(""));

    const auto runs = asepriteRuns(name, layers);
    std::vector<std::string> outputs;
    for (const AsepriteRun& run : runs) {
        if (runIn(workDir, commandLine(options.aseprite, run.args)) != 0) {
            log::error("cook: Aseprite failed exporting {} from {}", run.output, name);
            return false;
        }
        outputs.push_back(run.output);
    }
    outputs.insert(outputs.begin() + 1, stem(name) + ".json");

    if (!options.check) {
        for (const std::string& o : outputs) log::info("cook: wrote {}", (folder / o).string());
        return true;
    }
    bool same = true;
    for (const std::string& o : outputs) {
        const auto fresh = readFile(workDir / o);
        const auto committed = readFile(folder / o);
        if (!committed) {
            log::error("cook: {} is not committed", (folder / o).string());
            same = false;
        } else if (fresh != committed) {
            log::error("cook: {} differs from a fresh export ({})", (folder / o).string(),
                       (workDir / o).string());
            same = false;
        } else {
            log::info("cook: {} matches", (folder / o).string());
        }
    }
    return same;
}

std::vector<std::filesystem::path> findAsepriteFiles(const std::filesystem::path& path) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec)) {
        files.push_back(path);
        return files;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(path, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        const auto ext = it->path().extension();
        if (it->is_regular_file(ec) && (ext == ".aseprite" || ext == ".ase")) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace obskur::cook
