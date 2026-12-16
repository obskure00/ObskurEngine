#include "sim/data/strings.hpp"

#include "core/log.hpp"
#include "sim/assets/vfs.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>

namespace obskur::data {
namespace {

const Strings* gActive = nullptr;

struct CsvRow {
    int line = 0;
    std::vector<std::string> cells;
};

// RFC 4180 with comment lines: quoted cells may hold commas, "" and line breaks.
std::vector<CsvRow> parseCsv(std::string_view text, std::vector<std::string>& errors) {
    std::vector<CsvRow> rows;
    std::size_t i = 0;
    int line = 1;
    if (text.starts_with("\xEF\xBB\xBF")) i = 3; // a byte order mark from a spreadsheet
    while (i < text.size()) {
        if (text[i] == '#') { // a comment line
            while (i < text.size() && text[i] != '\n') ++i;
            if (i < text.size()) ++i;
            ++line;
            continue;
        }
        CsvRow row;
        row.line = line;
        std::string cell;
        bool done = false;
        while (!done) {
            if (i < text.size() && text[i] == '"') {
                ++i;
                const int start = line;
                bool closed = false;
                while (i < text.size()) {
                    const char c = text[i++];
                    if (c == '"') {
                        if (i < text.size() && text[i] == '"') {
                            cell += '"';
                            ++i;
                        } else {
                            closed = true;
                            break;
                        }
                    } else {
                        if (c == '\n') ++line;
                        if (c != '\r') cell += c;
                    }
                }
                if (!closed) errors.push_back(std::format("{}: unclosed quote", start));
            }
            while (i < text.size() && text[i] != ',' && text[i] != '\n') {
                if (text[i] != '\r') cell += text[i];
                ++i;
            }
            row.cells.push_back(std::move(cell));
            cell.clear();
            if (i >= text.size()) {
                done = true;
            } else if (text[i] == ',') {
                ++i;
            } else { // '\n'
                ++i;
                ++line;
                done = true;
            }
        }
        const bool blank = row.cells.size() == 1 && row.cells[0].empty();
        if (!blank) rows.push_back(std::move(row));
    }
    return rows;
}

// The line of a byte offset.
int lineAt(std::string_view text, std::size_t offset) {
    return 1 +
           static_cast<int>(std::count(
               text.begin(),
               text.begin() + static_cast<std::ptrdiff_t>(std::min(offset, text.size())), '\n'));
}

std::string stem(std::string_view path) {
    const std::size_t slash = path.find_last_of('/');
    std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    const std::size_t dot = name.find_last_of('.');
    return std::string(dot == std::string_view::npos ? name : name.substr(0, dot));
}

} // namespace

std::string StringIssue::text() const {
    return line > 0 ? std::format("{}:{}: {}", file, line, message)
                    : std::format("{}: {}", file, message);
}

void Strings::note(std::string_view file, int line, std::string message) {
    issues_.push_back({std::string(file), line, std::move(message)});
}

void Strings::addLocale(std::string_view locale) {
    if (hasLocale(locale)) return;
    locales_.emplace_back(locale);
    if (fallback_.empty()) fallback_ = std::string(locale);
    if (locale_.empty()) locale_ = std::string(locale);
}

bool Strings::hasLocale(std::string_view locale) const {
    return std::find(locales_.begin(), locales_.end(), locale) != locales_.end();
}

void Strings::addCsv(std::string_view text, std::string_view file) {
    std::vector<std::string> errors;
    const auto rows = parseCsv(text, errors);
    for (const std::string& e : errors) {
        const std::size_t colon = e.find(':');
        note(file, std::stoi(e.substr(0, colon)), e.substr(colon + 2));
    }
    if (rows.empty()) {
        note(file, 0, "empty table (it needs a header: key,<locale>,...)");
        return;
    }
    const CsvRow& header = rows.front();
    if (header.cells.empty() || header.cells[0] != "key" || header.cells.size() < 2) {
        note(file, header.line, "the header is key,<locale>,...");
        return;
    }
    std::vector<std::string> columns;
    for (std::size_t c = 1; c < header.cells.size(); ++c) {
        const std::string& locale = header.cells[c];
        if (locale.empty()) {
            note(file, header.line, std::format("column {} has no locale", c + 1));
        } else {
            addLocale(locale);
        }
        columns.push_back(locale);
    }
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const CsvRow& row = rows[r];
        const std::string& key = row.cells[0];
        if (key.empty()) {
            note(file, row.line, "a row without a key");
            continue;
        }
        if (row.cells.size() > header.cells.size()) {
            note(file, row.line,
                 std::format("{} has {} cells, the header {}", key, row.cells.size(),
                             header.cells.size()));
        }
        const std::string origin = std::format("{}:{}", file, row.line);
        if (const auto it = keyOrigin_.find(key); it != keyOrigin_.end()) {
            note(file, row.line, std::format("duplicate key {} (first at {})", key, it->second));
        } else {
            keyOrigin_.emplace(key, origin);
        }
        for (std::size_t c = 1; c < row.cells.size() && c - 1 < columns.size(); ++c) {
            if (columns[c - 1].empty() || row.cells[c].empty()) continue;
            text_[columns[c - 1]][key] = row.cells[c];
        }
    }
    ++version_;
}

void Strings::addCooked(std::string_view locale, std::string_view json, std::string_view file) {
    const auto j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object()) {
        note(file, 0, "a cooked locale is a JSON object of key to text");
        return;
    }
    addLocale(locale);
    auto& table = text_[std::string(locale)];
    for (const auto& [key, value] : j.items()) {
        if (!value.is_string()) {
            note(file, 0, std::format("{} is not text", key));
            continue;
        }
        keyOrigin_.try_emplace(key, std::string(file));
        table.try_emplace(key, value.get<std::string>()); // a table read before it wins
    }
    ++version_;
}

void Strings::addLocales(std::string_view json, std::string_view file) {
    const auto j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object()) {
        note(file, 0, "locales.json is an object of locale to {name, font}");
        return;
    }
    for (const auto& [locale, value] : j.items()) {
        if (!value.is_object()) {
            note(file, lineAt(json, json.find('"' + locale + '"')),
                 std::format("{} is not an object", locale));
            continue;
        }
        LocaleInfo i;
        if (value.contains("name") && value["name"].is_string()) i.name = value["name"];
        if (value.contains("font") && value["font"].is_string()) i.font = value["font"];
        info_[locale] = std::move(i);
    }
}

void Strings::clear() {
    locales_.clear();
    text_.clear();
    keyOrigin_.clear();
    info_.clear();
    issues_.clear();
    stamps_.clear();
    missing_.clear();
    fallback_.clear();
    ++version_;
}

void Strings::load(const assets::Vfs& vfs, std::string_view folder) {
    const std::string keepLocale = locale_;
    clear();
    locale_.clear();
    folder_ = std::string(folder);
    std::vector<std::string> cooked;
    for (const std::string& file : vfs.list(folder, ".csv")) {
        stamps_[file] = vfs.modifiedTime(file).value_or(-1);
        if (const auto text = vfs.readText(file)) {
            addCsv(*text, file);
        } else {
            note(file, 0, "cannot read");
        }
    }
    for (const std::string& file : vfs.list(folder, ".json")) {
        stamps_[file] = vfs.modifiedTime(file).value_or(-1);
        const auto text = vfs.readText(file);
        if (!text) {
            note(file, 0, "cannot read");
        } else if (stem(file) == "locales") {
            addLocales(*text, file);
        } else {
            addCooked(stem(file), *text, file);
        }
    }
    if (!keepLocale.empty() && hasLocale(keepLocale)) {
        locale_ = keepLocale;
    } else {
        locale_ = fallback_;
    }
    for (const StringIssue& issue : issues_) log::warn("{}", issue.text());
    ++version_;
}

std::vector<std::string> Strings::reloadChanged(const assets::Vfs& vfs) {
    std::map<std::string, std::int64_t> now;
    for (const char* ext : {".csv", ".json"}) {
        for (const std::string& file : vfs.list(folder_, ext)) {
            now[file] = vfs.modifiedTime(file).value_or(-1);
        }
    }
    std::vector<std::string> changed;
    for (const auto& [file, t] : now) {
        const auto it = stamps_.find(file);
        if (it == stamps_.end() || it->second != t) changed.push_back(file);
    }
    for (const auto& [file, t] : stamps_) {
        if (!now.contains(file)) changed.push_back(file);
    }
    if (changed.empty()) return changed;
    load(vfs, folder_);
    for (const std::string& file : changed) log::info("{}: strings reloaded", file);
    return changed;
}

bool Strings::setLocale(std::string_view locale) {
    if (!hasLocale(locale)) return false;
    if (locale_ != locale) {
        locale_ = std::string(locale);
        ++version_;
    }
    return true;
}

LocaleInfo Strings::info(std::string_view locale) const {
    LocaleInfo out;
    if (const auto it = info_.find(locale); it != info_.end()) out = it->second;
    if (out.name.empty()) out.name = std::string(locale);
    return out;
}

const std::string* Strings::find(std::string_view locale, std::string_view key) const {
    const auto t = text_.find(locale);
    if (t == text_.end()) return nullptr;
    const auto it = t->second.find(key);
    return it != t->second.end() ? &it->second : nullptr;
}

bool Strings::contains(std::string_view key) const {
    return keyOrigin_.contains(key);
}

std::string Strings::tr(std::string_view key) const {
    if (const std::string* s = find(locale_, key)) return *s;
    if (const std::string* s = find(fallback_, key)) return *s;
    for (const std::string& l : locales_) { // any locale beats the bare key
        if (const std::string* s = find(l, key)) return *s;
    }
    if (!missing_.contains(key)) {
        missing_.emplace(key);
        log::warn("strings: no text for key {}", key);
    }
    return std::string(key);
}

std::string Strings::tr(std::string_view key,
                        const std::vector<std::pair<std::string, std::string>>& args) const {
    return format(tr(key), args);
}

std::vector<std::string> Strings::keys() const {
    std::vector<std::string> out;
    out.reserve(keyOrigin_.size());
    for (const auto& [key, origin] : keyOrigin_) out.push_back(key);
    return out;
}

std::vector<std::string> Strings::untranslated(std::string_view locale) const {
    std::vector<std::string> out;
    for (const auto& [key, origin] : keyOrigin_) {
        if (find(locale, key) == nullptr) out.push_back(key);
    }
    return out;
}

std::string Strings::cookedJson(std::string_view locale) const {
    nlohmann::ordered_json j = nlohmann::ordered_json::object();
    if (const auto t = text_.find(locale); t != text_.end()) {
        for (const auto& [key, text] : t->second) j[key] = text;
    }
    return j.dump(2) + "\n";
}

void setActiveStrings(const Strings* strings) {
    gActive = strings;
}

const Strings* activeStrings() {
    return gActive;
}

std::string format(std::string_view text,
                   const std::vector<std::pair<std::string, std::string>>& args) {
    if (args.empty()) return std::string(text);
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '{') {
            const std::size_t close = text.find('}', i + 1);
            if (close != std::string_view::npos) {
                const std::string_view name = text.substr(i + 1, close - i - 1);
                const auto it = std::find_if(args.begin(), args.end(),
                                             [name](const auto& a) { return a.first == name; });
                if (it != args.end()) {
                    out += it->second;
                    i = close + 1;
                    continue;
                }
            }
        }
        out += text[i++];
    }
    return out;
}

} // namespace obskur::data

namespace obskur {

std::string tr(std::string_view key) {
    const data::Strings* s = data::activeStrings();
    return s ? s->tr(key) : std::string(key);
}

std::string tr(std::string_view key, const std::vector<std::pair<std::string, std::string>>& args) {
    const data::Strings* s = data::activeStrings();
    return s ? s->tr(key, args) : data::format(key, args);
}

bool isKeyRef(std::string_view text) {
    if (text.size() < 2 || text[0] != '@' || text[1] == '@') return false;
    return std::none_of(text.begin(), text.end(),
                        [](char c) { return c == ' ' || c == '\n' || c == '\t'; });
}

std::string localise(std::string_view text) {
    if (text.starts_with("@@")) return std::string(text.substr(1));
    if (!isKeyRef(text)) return std::string(text);
    return tr(text.substr(1));
}

} // namespace obskur
