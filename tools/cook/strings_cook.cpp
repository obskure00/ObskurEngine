#include "tools/cook/strings_cook.hpp"
#include "core/local_file.hpp"

#include "rpg/save/save.hpp"
#include <algorithm>
#include <format>

namespace obskur::cook {
namespace {

bool keyChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
           c == '_' || c == '-';
}

bool scannable(const std::filesystem::path& p) {
    const std::string ext = p.extension().string();
    return ext == ".lua" || ext == ".json" || ext == ".cpp" || ext == ".hpp" || ext == ".ink";
}

} // namespace

bool StringsReport::ok(bool strict) const {
    if (!issues.empty() || !missing.empty()) return false;
    if (strict) {
        for (const auto& [locale, keys] : untranslated) {
            if (!keys.empty()) return false;
        }
    }
    return true;
}

std::vector<std::pair<std::string, int>> findStringRefs(std::string_view text, bool ink) {
    std::vector<std::pair<std::string, int>> out;
    int line = 1;
    const auto takeKey = [&](std::size_t from) {
        std::size_t end = from;
        while (end < text.size() && keyChar(text[end])) ++end;
        return std::string(text.substr(from, end - from));
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\n') {
            ++line;
            continue;
        }
        if (ink) {
            if (text.substr(i).starts_with("#id:")) {
                std::string key = takeKey(i + 4);
                if (!key.empty()) out.emplace_back(std::move(key), line);
            }
            continue;
        }
        // "@key" (a whole string), and tr("key").
        if (c == '"' && i + 2 < text.size() && text[i + 1] == '@' && text[i + 2] != '@') {
            std::string key = takeKey(i + 2);
            const std::size_t end = i + 2 + key.size();
            if (!key.empty() && end < text.size() && text[end] == '"') {
                out.emplace_back(std::move(key), line);
            }
        } else if (text.substr(i).starts_with("tr(") &&
                   (i == 0 || !(keyChar(text[i - 1]) || text[i - 1] == ':'))) {
            std::size_t j = i + 3;
            while (j < text.size() && text[j] == ' ') ++j;
            if (j < text.size() && (text[j] == '"' || text[j] == '\'')) {
                const char quote = text[j];
                std::string key = takeKey(j + 1);
                const std::size_t end = j + 1 + key.size();
                if (!key.empty() && end < text.size() && text[end] == quote) {
                    out.emplace_back(std::move(key), line);
                }
            }
        }
    }
    return out;
}

std::vector<std::filesystem::path> findStringTables(const std::vector<std::string>& inputs) {
    std::vector<std::filesystem::path> out;
    for (const std::string& input : inputs) {
        const std::filesystem::path p(input);
        std::error_code ec;
        if (std::filesystem::is_directory(p, ec)) {
            for (const auto& e : std::filesystem::recursive_directory_iterator(p, ec)) {
                if (e.is_regular_file() && e.path().extension() == ".csv") out.push_back(e.path());
            }
        } else if (std::filesystem::is_regular_file(p, ec)) {
            out.push_back(p);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

StringsReport checkStrings(data::Strings& strings, const std::vector<std::filesystem::path>& tables,
                           const std::vector<std::string>& scan) {
    StringsReport report;
    for (const auto& file : tables) {
        if (const auto text = readLocalText(file))
            strings.addCsv(*text, file.generic_string());
        else
            report.issues.push_back("cannot read " + file.generic_string());
    }
    for (const data::StringIssue& issue : strings.issues()) report.issues.push_back(issue.text());
    for (const std::string& locale : strings.locales()) {
        report.untranslated[locale] = strings.untranslated(locale);
    }
    if (scan.empty()) return report;
    report.scanned = true;
    std::set<std::string, std::less<>> used;
    for (const std::string& root : scan) {
        std::error_code ec;
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory(root, ec)) {
            for (const auto& e : std::filesystem::recursive_directory_iterator(root, ec)) {
                if (e.is_regular_file() && scannable(e.path())) files.push_back(e.path());
            }
        } else {
            files.emplace_back(root);
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) {
            const bool ink = file.extension() == ".ink";
            const auto text = readLocalText(file);
            if (!text) {
                report.issues.push_back("cannot read " + file.generic_string());
                continue;
            }
            for (auto& [key, line] : findStringRefs(*text, ink)) {
                if (!strings.contains(key)) {
                    report.missing[key].push_back(
                        std::format("{}:{}", file.generic_string(), line));
                }
                used.insert(std::move(key));
            }
        }
    }
    for (const std::string& key : strings.keys()) {
        if (!used.contains(key)) report.unused.push_back(key);
    }
    return report;
}

bool writeCookedStrings(const data::Strings& strings, const std::filesystem::path& out) {
    // A locale names one file, never an output path. Validate all names before writing.
    for (const auto& locale : strings.locales()) {
        if (locale.empty() || locale.find_first_of("/\\:") != std::string::npos ||
            locale.find('\0') != std::string::npos)
            return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    if (ec) return false;
    for (const auto& locale : strings.locales())
        if (!rpg::writeAtomic(out / (locale + ".json"), strings.cookedJson(locale))) return false;
    return true;
}

} // namespace obskur::cook
