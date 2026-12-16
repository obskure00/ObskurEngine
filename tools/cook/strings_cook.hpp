#pragma once

// obskur_cook strings (ARCHITECTURE.md §15.13, D22, roadmap M11.4): reads string tables (CSV),
// writes one cooked JSON per locale, and reports what is wrong with them: table problems (bad
// rows, duplicate keys), cells left empty per locale, keys the game refers to that no table has
// (missing) and keys no file refers to (unused).
//
// References are found in the scanned folders: "@key" strings and tr("key") calls in .lua,
// .json, .cpp and .hpp files, and #id:key line tags in .ink files.

#include "sim/data/strings.hpp"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::cook {

struct StringsReport {
    std::vector<std::string> issues;                          // table problems
    std::map<std::string, std::vector<std::string>> untranslated; // locale → keys
    std::map<std::string, std::vector<std::string>> missing;  // key → "file:line" references
    std::vector<std::string> unused;
    bool scanned = false;
    // Problems that fail the command: table issues and missing keys (and, strict, empty cells).
    bool ok(bool strict) const;
};

// The keys text refers to, each with its 1-based line. ink: the file is Ink (#id: tags).
std::vector<std::pair<std::string, int>> findStringRefs(std::string_view text, bool ink);

// The CSV files of the inputs (files, or folders searched recursively), sorted.
std::vector<std::filesystem::path> findStringTables(const std::vector<std::string>& inputs);

// Loads the tables into strings and checks them against the references under scan (none: no
// missing or unused report).
StringsReport checkStrings(data::Strings& strings, const std::vector<std::filesystem::path>& tables,
                           const std::vector<std::string>& scan);

// Writes <out>/<locale>.json for every locale; false if a file could not be written.
bool writeCookedStrings(const data::Strings& strings, const std::filesystem::path& out);

} // namespace obskur::cook
