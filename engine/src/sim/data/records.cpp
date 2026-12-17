#include "sim/data/records.hpp"

#include "core/log.hpp"
#include "sim/assets/vfs.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <set>

namespace obskur::data {
namespace {

using Json = nlohmann::json;

// The 1-based line of the first `"key":` at or after `from` in text, and its offset; line 0 when
// it is not found.
std::pair<int, std::size_t> findKey(std::string_view text, std::string_view key,
                                    std::size_t from = 0) {
    const std::string quoted = "\"" + std::string(key) + "\"";
    std::size_t at = from;
    while ((at = text.find(quoted, at)) != std::string_view::npos) {
        std::size_t after = at + quoted.size();
        while (after < text.size() && (text[after] == ' ' || text[after] == '\t' ||
                                       text[after] == '\r' || text[after] == '\n')) {
            ++after;
        }
        if (after < text.size() && text[after] == ':') {
            const auto line =
                1 + std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n');
            return {static_cast<int>(line), at};
        }
        at += quoted.size();
    }
    return {0, from};
}

std::optional<scene::FieldValue> fieldFromJson(const Json& j) {
    if (j.is_boolean()) return scene::FieldValue::ofBool(j.get<bool>());
    if (j.is_number()) return scene::FieldValue::ofNumber(j.get<double>());
    if (j.is_string()) return scene::FieldValue::ofText(j.get<std::string>());
    if (j.is_array()) {
        std::vector<double> list;
        for (const auto& v : j) {
            if (!v.is_number()) return std::nullopt;
            list.push_back(v.get<double>());
        }
        return scene::FieldValue::ofList(std::move(list));
    }
    return std::nullopt;
}

// A record as written, before inheritance.
struct Raw {
    Json fields;
    std::string file;
    std::string text; // the file's text, for field lines
    int line = 0;
    std::size_t offset = 0;
};

} // namespace

std::string Issue::text() const {
    if (line > 0) return std::format("{}:{}: {}", file, line, message);
    return std::format("{}: {}", file, message);
}

std::vector<Issue> Records::load(const assets::Vfs& vfs, assets::AssetManager* assets) {
    return load(
        RecordSource{
            .list = [&vfs](std::string_view folder) { return vfs.list(folder, ".json"); },
            .read = [&vfs](std::string_view file) { return vfs.readText(file); },
            .modifiedTime = [&vfs](std::string_view file) { return vfs.modifiedTime(file); }},
        assets);
}

std::vector<RecordTypeInfo> Records::types() const {
    std::vector<RecordTypeInfo> out;
    for (const auto& [hash, type] : types_) {
        RecordTypeInfo info{.name = type.name, .folder = type.folder, .hash = hash, .fields = {}};
        const entt::meta_any instance = type.meta.construct();
        for (const RecordField& f : type.fields) {
            const entt::meta_data data = type.meta.data(entt::hashed_string::value(f.name.c_str()));
            RecordTypeInfo::Field field;
            field.name = f.name;
            if (f.refId != nullptr) {
                field.widget = scene::FieldWidget::Text;
                field.defaultValue = scene::FieldValue::ofText(f.refId(data.get(instance)));
                if (const auto t = types_.find(f.refTarget); t != types_.end()) {
                    field.refType = t->second.name;
                }
            } else {
                const scene::InspectedField read = scene::inspectField(type.meta, data, instance);
                field.widget = read.widget;
                field.enumInfo = read.enumInfo;
                field.defaultValue = read.value;
            }
            info.fields.push_back(std::move(field));
        }
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return out;
}

std::vector<Issue> Records::load(const RecordSource& source, assets::AssetManager* assets) {
    issues_.clear();
    stamps_.clear();
    auto issue = [this](std::string file, int line, std::string message) {
        issues_.push_back({.file = std::move(file), .line = line, .message = std::move(message)});
    };
    const scene::PrefabContext ctx{.assets = assets, .keep = nullptr};

    for (auto& [hash, type] : types_) {
        type.records.clear();
        // Read every file of the type; ids are unique across them.
        std::map<std::string, Raw, std::less<>> raws;
        for (const std::string& file : source.list("data/" + type.folder)) {
            stamps_[file] =
                source.modifiedTime ? source.modifiedTime(file).value_or(-1) : std::int64_t{-1};
            const auto text = source.read(file);
            if (!text) {
                issue(file, 0, "cannot be read");
                continue;
            }
            const Json doc = Json::parse(*text, nullptr, false);
            if (doc.is_discarded() || !doc.is_object()) {
                // Find the line of the syntax error for the message.
                int line = 0;
                try {
                    const Json again = Json::parse(*text);
                    (void)again;
                } catch (const Json::parse_error& e) {
                    const auto upTo = std::min<std::size_t>(e.byte, text->size());
                    line = 1 + static_cast<int>(std::count(
                                   text->begin(), text->begin() + static_cast<std::ptrdiff_t>(upTo),
                                   '\n'));
                }
                issue(file, line, "not a JSON object of records");
                continue;
            }
            for (const auto& [id, fields] : doc.items()) {
                const auto [line, offset] = findKey(*text, id);
                if (!fields.is_object()) {
                    issue(file, line, std::format("{}: a record is a JSON object", id));
                    continue;
                }
                if (const auto it = raws.find(id); it != raws.end()) {
                    issue(file, line,
                          std::format("{}: duplicate id (first in {}:{})", id, it->second.file,
                                      it->second.line));
                    continue;
                }
                raws.emplace(id, Raw{.fields = fields,
                                     .file = file,
                                     .text = *text,
                                     .line = line,
                                     .offset = offset});
            }
        }

        // Inheritance: a record's fields over its base's, resolved recursively.
        std::map<std::string, std::optional<Json>, std::less<>> merged;
        std::function<std::optional<Json>(const std::string&, std::set<std::string>&)> resolve =
            [&](const std::string& id, std::set<std::string>& chain) -> std::optional<Json> {
            if (const auto it = merged.find(id); it != merged.end()) return it->second;
            const Raw& raw = raws.at(id);
            Json out = Json::object();
            if (const auto b = raw.fields.find("base"); b != raw.fields.end()) {
                const int line = findKey(raw.text, "base", raw.offset).first;
                if (!b->is_string()) {
                    issue(raw.file, line, std::format("{}: base must be a record id", id));
                    return merged[id] = std::nullopt;
                }
                const std::string base = b->get<std::string>();
                if (!raws.contains(base)) {
                    issue(raw.file, line,
                          std::format("{}: base {} is not a {} record", id, base, type.name));
                    return merged[id] = std::nullopt;
                }
                if (!chain.insert(id).second || chain.contains(base)) {
                    issue(raw.file, line, std::format("{}: base chain loops through {}", id, base));
                    return merged[id] = std::nullopt;
                }
                const auto parent = resolve(base, chain);
                if (!parent) return merged[id] = std::nullopt;
                out = *parent;
            }
            for (const auto& [k, v] : raw.fields.items()) {
                if (k != "base") out[k] = v;
            }
            return merged[id] = out;
        };

        for (const auto& [id, raw] : raws) {
            std::set<std::string> chain;
            const auto fields = resolve(id, chain);
            if (!fields) continue;
            entt::meta_any value = type.meta.construct();
            bool ok = true;
            for (const auto& [name, json] : fields->items()) {
                const auto f = std::find_if(type.fields.begin(), type.fields.end(),
                                            [&](const RecordField& rf) { return rf.name == name; });
                const int line = findKey(raw.text, name, raw.offset).first;
                if (f == type.fields.end()) {
                    issue(raw.file, line,
                          std::format("{}: {} has no field {}", id, type.name, name));
                    ok = false;
                    continue;
                }
                const entt::meta_data data =
                    type.meta.data(entt::hashed_string::value(name.c_str()));
                entt::meta_any field;
                if (f->makeRef != nullptr) {
                    if (json.is_string()) field = f->makeRef(json.get<std::string>());
                } else if (const auto v = fieldFromJson(json)) {
                    field = scene::convertField(data.type(), *v, raw.file, ctx);
                }
                if (!field || !data.set(value, field)) {
                    issue(raw.file, line, std::format("{}: {}: the value does not fit", id, name));
                    ok = false;
                }
            }
            if (!ok) continue;
            if (const entt::meta_data idField = type.meta.data(entt::hashed_string::value("id"))) {
                idField.set(value, id);
            }
            type.records.emplace(
                id, Record{.value = std::move(value), .file = raw.file, .line = raw.line});
        }
    }

    // References: every Ref field names a record of its type.
    for (const auto& [hash, type] : types_) {
        for (const auto& [id, record] : type.records) {
            for (const RecordField& f : type.fields) {
                if (f.refId == nullptr) continue;
                const entt::meta_data data =
                    type.meta.data(entt::hashed_string::value(f.name.c_str()));
                const std::string target = f.refId(data.get(record.value));
                if (target.empty()) continue;
                const auto t = types_.find(f.refTarget);
                if (t == types_.end() || !t->second.records.contains(target)) {
                    issue(record.file, record.line,
                          std::format("{}: {} refers to {}, which does not exist", id, f.name,
                                      target));
                }
            }
        }
    }
    if (logIssues) {
        for (const Issue& i : issues_) log::error("{}", i.text());
    }
    return issues_;
}

std::vector<std::string> Records::reloadChanged(const assets::Vfs& vfs,
                                                assets::AssetManager* assets,
                                                const ValidateReload& validate) {
    std::map<std::string, std::int64_t> now;
    for (const auto& [hash, type] : types_) {
        for (const std::string& file : vfs.list("data/" + type.folder, ".json")) {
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
    if (validate) {
        Records staged = *this;
        staged.load(vfs, assets);
        if (staged.issues_.empty()) {
            if (auto reason = validate(staged, changed)) {
                staged.issues_.push_back({changed.front(), 0, *reason});
                if (logIssues) log::error("{}", staged.issues_.back().text());
            }
        }
        if (!staged.issues_.empty()) {
            issues_ = std::move(staged.issues_);
            stamps_ = std::move(now);
            return {};
        }
        *this = std::move(staged);
    } else {
        load(vfs, assets);
    }
    for (const std::string& file : changed) log::info("{}: records reloaded", file);
    return changed;
}

const entt::meta_any* Records::findAny(entt::id_type type, std::string_view id) const {
    const auto t = types_.find(type);
    if (t == types_.end()) return nullptr;
    const auto r = t->second.records.find(id);
    return r != t->second.records.end() ? &r->second.value : nullptr;
}

std::vector<std::string> Records::idsOf(entt::id_type type) const {
    std::vector<std::string> out;
    const auto t = types_.find(type);
    if (t == types_.end()) return out;
    for (const auto& [id, r] : t->second.records) out.push_back(id);
    return out;
}

std::optional<Issue> Records::originOf(entt::id_type type, std::string_view id) const {
    const auto t = types_.find(type);
    if (t == types_.end()) return std::nullopt;
    const auto r = t->second.records.find(id);
    if (r == t->second.records.end()) return std::nullopt;
    return Issue{.file = r->second.file, .line = r->second.line, .message = std::string(id)};
}

std::size_t Records::size() const {
    std::size_t n = 0;
    for (const auto& [hash, type] : types_) n += type.records.size();
    return n;
}

} // namespace obskur::data
