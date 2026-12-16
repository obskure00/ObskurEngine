#pragma once

// String tables and locales (ARCHITECTURE.md §15.13, D22, roadmap M11.4).
//
// A string table is a CSV file with a key column and one column per locale:
//
//   key,en,de
//   menu.start,Start,Starten
//   menu.quit,"Quit, now","Beenden, sofort"
//
// Quoted cells may hold commas, doubled quotes and line breaks; a line starting with '#' is a
// comment. A project keeps its tables under strings/ (any number of files); strings/locales.json
// may give each locale a display name and its own UI font:
//
//   {"en": {"name": "English"}, "ja": {"name": "日本語", "font": "ui/kana.fnt"}}
//
// obskur_cook strings cooks the tables to one JSON object per locale (strings/<locale>.json,
// {"key": "text"}), which the runtime also reads. tr(key) gives the text in the current locale,
// then in the fallback locale (the first column of the first table), then the key itself; every
// key asked for and found nowhere is kept for the missing-key report. Text written @key in UI
// widgets, records and scripts is a key reference: localise() resolves it, so switching the
// locale changes every visible label at the next frame.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {
class Vfs;
}

namespace obskur::data {

struct StringIssue {
    std::string file;
    int line = 0; // 1-based; 0 when unknown
    std::string message;
    std::string text() const;
};

struct LocaleInfo {
    std::string name; // display name; the locale id when empty
    std::string font; // the UI font of the locale; empty: the theme's
};

class Strings {
public:
    // Adds the rows of a CSV table. A key already present is replaced (and reported as a
    // duplicate); problems are kept in issues().
    void addCsv(std::string_view text, std::string_view file);
    // Adds a cooked locale: a JSON object of key → text. Keys a CSV table already gave keep that
    // text, so a stale cooked file beside its table changes nothing.
    void addCooked(std::string_view locale, std::string_view json, std::string_view file);
    // Adds locale names and fonts from a locales.json text.
    void addLocales(std::string_view json, std::string_view file);

    // Reads every *.csv under folder, the cooked <locale>.json files and locales.json, replacing
    // what was loaded. The current locale is kept when it still exists, else the fallback.
    void load(const assets::Vfs& vfs, std::string_view folder = "strings");
    // Loads again if a file under the folder changed, appeared or vanished; returns the changed
    // files (empty: nothing to do).
    std::vector<std::string> reloadChanged(const assets::Vfs& vfs);
    void clear();

    // Locales in the order their columns first appeared (cooked ones after).
    const std::vector<std::string>& locales() const { return locales_; }
    bool hasLocale(std::string_view locale) const;
    const std::string& locale() const { return locale_; }
    const std::string& fallbackLocale() const { return fallback_; }
    // Switches the locale; false (and nothing changes) for an unknown one.
    bool setLocale(std::string_view locale);
    void setFallbackLocale(std::string_view locale) { fallback_ = std::string(locale); }
    // Grows with every change of locale or of the loaded text, so a cache can tell it is stale.
    std::uint32_t version() const { return version_; }

    LocaleInfo info(std::string_view locale) const;

    // The text for key: current locale, then the fallback, then the key itself (and the key
    // joins missingKeys()). "{name}" in the text is replaced from args, given as name, value
    // pairs.
    std::string tr(std::string_view key) const;
    std::string tr(std::string_view key,
                   const std::vector<std::pair<std::string, std::string>>& args) const;
    // The text of key in one locale, or null.
    const std::string* find(std::string_view locale, std::string_view key) const;
    bool contains(std::string_view key) const;

    // Every key of every table, sorted.
    std::vector<std::string> keys() const;
    // Keys asked for through tr() that no table has.
    const std::set<std::string, std::less<>>& missingKeys() const { return missing_; }
    // Keys that have text in some locale but none (or an empty cell) in this one.
    std::vector<std::string> untranslated(std::string_view locale) const;
    const std::vector<StringIssue>& issues() const { return issues_; }
    // Files read by the last load.
    const std::map<std::string, std::int64_t>& files() const { return stamps_; }

    // A locale as cooked JSON ({"key": "text"}, keys sorted), only its own cells.
    std::string cookedJson(std::string_view locale) const;

private:
    void addLocale(std::string_view locale);
    void note(std::string_view file, int line, std::string message);

    std::vector<std::string> locales_;
    std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> text_;
    std::map<std::string, std::string, std::less<>> keyOrigin_; // key → "file:line"
    std::map<std::string, LocaleInfo, std::less<>> info_;
    std::string locale_;
    std::string fallback_;
    std::uint32_t version_ = 0;
    std::vector<StringIssue> issues_;
    std::map<std::string, std::int64_t> stamps_;
    std::string folder_ = "strings";
    mutable std::set<std::string, std::less<>> missing_;
};

// The table tr() and localise() read; the engine sets its own. Null: keys come back unchanged.
void setActiveStrings(const Strings* strings);
const Strings* activeStrings();

// "{name}" placeholders replaced from args.
std::string format(std::string_view text,
                   const std::vector<std::pair<std::string, std::string>>& args);

} // namespace obskur::data

namespace obskur {

// The active table's text for key (data::Strings::tr).
std::string tr(std::string_view key);
std::string tr(std::string_view key, const std::vector<std::pair<std::string, std::string>>& args);
// Text written @key is the text of key; "@@..." is a literal '@'; anything else is itself.
std::string localise(std::string_view text);
// True for text localise() would look up.
bool isKeyRef(std::string_view text);

} // namespace obskur
