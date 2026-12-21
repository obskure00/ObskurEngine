#include "sim/data/record_db.hpp"

#include "core/log.hpp"
#include "sim/assets/vfs.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <utility>

namespace obskur::data {
namespace {

char lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsNoCase(std::string_view text, std::string_view word) {
    if (word.empty()) return true;
    if (word.size() > text.size()) return false;
    for (std::size_t i = 0; i + word.size() <= text.size(); ++i) {
        bool all = true;
        for (std::size_t j = 0; j < word.size() && all; ++j) {
            all = lower(text[i + j]) == lower(word[j]);
        }
        if (all) return true;
    }
    return false;
}

bool validId(std::string_view id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_' || c == '-' || c == '.';
    });
}

} // namespace

nlohmann::ordered_json recordFieldToJson(const scene::FieldValue& v, scene::FieldWidget widget) {
    switch (v.kind) {
    case scene::FieldValue::Kind::Bool:
        return v.flag;
    case scene::FieldValue::Kind::Number:
        if (widget == scene::FieldWidget::Int && std::isfinite(v.number) &&
            std::abs(v.number) < 9.0e15) {
            return static_cast<std::int64_t>(std::llround(v.number));
        }
        return v.number;
    case scene::FieldValue::Kind::Text:
        return v.text;
    case scene::FieldValue::Kind::List: {
        nlohmann::ordered_json list = nlohmann::ordered_json::array();
        for (const double d : v.list) {
            if (widget == scene::FieldWidget::IVec2) {
                list.push_back(static_cast<std::int64_t>(std::llround(d)));
            } else {
                list.push_back(d);
            }
        }
        return list;
    }
    }
    return nullptr;
}

std::optional<scene::FieldValue> recordFieldFromJson(const nlohmann::ordered_json& j) {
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

RecordDb::RecordDb(Records& records, const assets::Vfs& vfs, std::filesystem::path writeRoot,
                   Grammar grammar)
    : grammar_(std::move(grammar)),
      records_(&records),
      vfs_(&vfs),
      writeRoot_(std::move(writeRoot)) {
    open();
}

void RecordDb::open() {
    last_.reset();
    previousDirty_.clear();
    originals_.clear();
    types_ = records_->types();
    docs_.clear();
    index_.clear();
    dirty_.clear();
    issues_.clear();
    for (const RecordTypeInfo& type : types_) {
        auto& ids = index_[type.name];
        for (const std::string& file : vfs_->list("data/" + type.folder, ".json")) {
            const auto text = vfs_->readText(file);
            Doc doc;
            if (text) {
                doc.json = Json::parse(*text, nullptr, false);
                if (doc.json.is_discarded() || !doc.json.is_object()) {
                    log::warn("{}: not a JSON object of records; the Database panel leaves it "
                              "alone",
                              file);
                    continue;
                }
            }
            for (const auto& [id, fields] : doc.json.items()) {
                if (fields.is_object()) ids.try_emplace(id, file);
            }
            docs_[file] = std::move(doc);
            if (text) originals_[file] = *text;
        }
    }
}

const RecordTypeInfo* RecordDb::type(std::string_view name) const {
    for (const RecordTypeInfo& t : types_) {
        if (t.name == name) return &t;
    }
    return nullptr;
}

const std::string* RecordDb::fileOf(std::string_view type, std::string_view id) const {
    const auto t = index_.find(type);
    if (t == index_.end()) return nullptr;
    const auto it = t->second.find(id);
    return it != t->second.end() ? &it->second : nullptr;
}

const RecordDb::Json* RecordDb::fieldsOf(std::string_view type, std::string_view id) const {
    const std::string* file = fileOf(type, id);
    if (file == nullptr) return nullptr;
    const auto d = docs_.find(*file);
    if (d == docs_.end()) return nullptr;
    const auto it = d->second.json.find(std::string(id));
    return it != d->second.json.end() ? &*it : nullptr;
}

RecordDb::Json* RecordDb::fieldsOf(std::string_view type, std::string_view id) {
    return const_cast<Json*>(std::as_const(*this).fieldsOf(type, id));
}

bool RecordDb::contains(std::string_view type, std::string_view id) const {
    return fileOf(type, id) != nullptr;
}

std::vector<RecordDb::Entry> RecordDb::list(std::string_view type, std::string_view filter) const {
    std::vector<Entry> out;
    const RecordTypeInfo* info = this->type(type);
    if (info == nullptr) return out;
    for (const auto& [file, doc] : docs_) {
        if (!file.starts_with("data/" + info->folder + "/")) continue;
        for (const auto& [id, fields] : doc.json.items()) {
            if (!fields.is_object()) continue;
            const std::string* indexed = fileOf(type, id);
            if (indexed == nullptr || *indexed != file) continue; // a duplicate id
            Entry e{.id = id, .file = file, .base = {}};
            if (const auto b = fields.find("base"); b != fields.end() && b->is_string()) {
                e.base = b->get<std::string>();
            }
            bool match =
                filter.empty() || containsNoCase(id, filter) || containsNoCase(e.base, filter);
            for (auto it = fields.begin(); !match && it != fields.end(); ++it) {
                match = it->is_string() ? containsNoCase(it->get<std::string>(), filter)
                                        : containsNoCase(it->dump(), filter);
            }
            if (match) out.push_back(std::move(e));
        }
    }
    return out;
}

std::string RecordDb::base(std::string_view type, std::string_view id) const {
    const Json* fields = fieldsOf(type, id);
    if (fields == nullptr) return {};
    const auto b = fields->find("base");
    return b != fields->end() && b->is_string() ? b->get<std::string>() : std::string();
}

std::optional<scene::FieldValue> RecordDb::value(std::string_view type, std::string_view id,
                                                 std::string_view field, bool* own) const {
    const RecordTypeInfo* info = this->type(type);
    if (info == nullptr) return std::nullopt;
    const auto f = std::find_if(info->fields.begin(), info->fields.end(),
                                [&](const auto& x) { return x.name == field; });
    if (f == info->fields.end()) return std::nullopt;
    if (own != nullptr) *own = false;
    std::string at(id);
    std::set<std::string> seen;
    for (bool first = true; !at.empty() && seen.insert(at).second; first = false) {
        const Json* fields = fieldsOf(type, at);
        if (fields == nullptr) break;
        if (const auto it = fields->find(std::string(field)); it != fields->end()) {
            if (own != nullptr) *own = first;
            return recordFieldFromJson(*it);
        }
        const auto b = fields->find("base");
        at = b != fields->end() && b->is_string() ? b->get<std::string>() : std::string();
    }
    return f->defaultValue;
}

bool RecordDb::checkNewId(std::string_view type, std::string_view id, std::string* error) const {
    const auto fail = [error](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    if (this->type(type) == nullptr) return fail(std::format("no record type {}", type));
    if (!validId(id)) return fail(std::format("{} is not an id (letters, digits, _ - .)", id));
    if (contains(type, id)) return fail(std::format("{} {} exists already", type, id));
    return true;
}

bool RecordDb::create(std::string_view type, std::string_view id, std::string_view file,
                      std::string* error) {
    if (!checkNewId(type, id, error)) return false;
    const RecordTypeInfo* info = this->type(type);
    const std::string prefix = "data/" + info->folder + "/";
    std::string path = file.empty() ? prefix + std::string(id) + ".json" : std::string(file);
    if (assets::normalizePath(path) != path || !path.starts_with(prefix) ||
        path.find('/', prefix.size()) != std::string::npos || !path.ends_with(".json")) {
        if (error != nullptr) *error = std::format("{} records live in {}*.json", type, prefix);
        return false;
    }
    Doc& doc = docs_[path];
    doc.json[std::string(id)] = Json::object();
    index_[std::string(type)][std::string(id)] = path;
    dirty_.insert(path);
    return true;
}

bool RecordDb::insertAfter(std::string_view type, std::string_view after, std::string_view id,
                           Json fields, std::string* error) {
    if (!checkNewId(type, id, error)) return false;
    const std::string* file = fileOf(type, after);
    if (file == nullptr) {
        if (error != nullptr) *error = std::format("no {} {}", type, after);
        return false;
    }
    const std::string path = *file;
    Json& doc = docs_[path].json;
    Json out = Json::object();
    for (auto& [key, value] : doc.items()) {
        out[key] = std::move(value);
        if (key == after) out[std::string(id)] = std::move(fields);
    }
    doc = std::move(out);
    index_[std::string(type)][std::string(id)] = path;
    dirty_.insert(path);
    return true;
}

bool RecordDb::duplicate(std::string_view type, std::string_view from, std::string_view id,
                         std::string* error) {
    const Json* fields = fieldsOf(type, from);
    return insertAfter(type, from, id, fields != nullptr ? *fields : Json::object(), error);
}

bool RecordDb::inherit(std::string_view type, std::string_view base, std::string_view id,
                       std::string* error) {
    Json fields = Json::object();
    fields["base"] = std::string(base);
    return insertAfter(type, base, id, std::move(fields), error);
}

bool RecordDb::remove(std::string_view type, std::string_view id) {
    const std::string* file = fileOf(type, id);
    if (file == nullptr) return false;
    const std::string path = *file;
    docs_[path].json.erase(std::string(id));
    index_[std::string(type)].erase(std::string(id));
    dirty_.insert(path);
    return true;
}

bool RecordDb::setField(std::string_view type, std::string_view id, std::string_view field,
                        const scene::FieldValue& value, std::string* error) {
    const auto fail = [error](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    const RecordTypeInfo* info = this->type(type);
    Json* fields = fieldsOf(type, id);
    if (info == nullptr || fields == nullptr) return fail(std::format("no {} {}", type, id));
    const auto f = std::find_if(info->fields.begin(), info->fields.end(),
                                [&](const auto& x) { return x.name == field; });
    if (f == info->fields.end() || field == "id") {
        return fail(std::format("{} has no field {} to set", type, field));
    }
    (*fields)[std::string(field)] = recordFieldToJson(value, f->widget);
    dirty_.insert(*fileOf(type, id));
    return true;
}

bool RecordDb::resetField(std::string_view type, std::string_view id, std::string_view field) {
    Json* fields = fieldsOf(type, id);
    if (fields == nullptr || fields->erase(std::string(field)) == 0) return false;
    dirty_.insert(*fileOf(type, id));
    return true;
}

bool RecordDb::setBase(std::string_view type, std::string_view id, std::string_view base,
                       std::string* error) {
    Json* fields = fieldsOf(type, id);
    if (fields == nullptr) {
        if (error != nullptr) *error = std::format("no {} {}", type, id);
        return false;
    }
    if (base.empty()) {
        fields->erase("base");
    } else {
        if (!contains(type, base) || base == id) {
            if (error != nullptr) *error = std::format("{} is not another {} record", base, type);
            return false;
        }
        std::set<std::string> seen{std::string(id)};
        for (std::string at(base); !at.empty(); at = this->base(type, at)) {
            if (!seen.insert(at).second) {
                if (error) *error = "Inheritance cycle";
                return false;
            }
        }
        // The base goes first, as hand-written files have it.
        Json out = Json::object();
        out["base"] = std::string(base);
        for (auto& [key, value] : fields->items()) {
            if (key != "base") out[key] = std::move(value);
        }
        *fields = std::move(out);
    }
    dirty_.insert(*fileOf(type, id));
    return true;
}

std::string RecordDb::fileText(std::string_view file) const {
    const auto d = docs_.find(file);
    if (d == docs_.end()) return {};
    return d->second.json.dump(2) + "\n";
}

const std::vector<Issue>& RecordDb::validate() {
    snapshot();
    return issues_;
}

std::optional<Records> RecordDb::snapshot() {
    Records scratch = *records_;
    issues_ = scratch.load(
        RecordSource{.list =
                         [this](std::string_view folder) {
                             std::set<std::string> files;
                             for (const std::string& f : vfs_->list(folder, ".json"))
                                 files.insert(f);
                             for (const auto& [file, doc] : docs_) {
                                 // Directly in folder. (No temporary string here:
                                 // GCC 16 reports a false -Wrestrict on folder + "/".)
                                 const std::string_view f = file;
                                 if (f.size() > folder.size() && f.starts_with(folder) &&
                                     f[folder.size()] == '/' &&
                                     f.find('/', folder.size() + 1) == std::string_view::npos) {
                                     files.insert(file);
                                 }
                             }
                             return std::vector<std::string>(files.begin(), files.end());
                         },
                     .read = [this](std::string_view file) -> std::optional<std::string> {
                         if (docs_.contains(file)) return fileText(file);
                         return vfs_->readText(file);
                     },
                     .modifiedTime = {}});
    if (grammar_.parse)
        for (const auto& edge : links()) {
            if (edge.field == "base" || contains(edge.targetType, edge.target)) continue;
            const auto& fields = type(edge.type)->fields;
            auto it = std::ranges::find(fields, edge.field, &RecordTypeInfo::Field::name);
            if (it != fields.end() && it->refType.empty())
                issues_.push_back({*fileOf(edge.type, edge.id), 0,
                                   std::format("{}: {} refers to missing {} {}", edge.id,
                                               edge.field, edge.targetType, edge.target)});
        }
    if (!issues_.empty()) return std::nullopt;
    return scratch;
}

std::optional<RecordDb::IssueTarget> RecordDb::issueTarget(const Issue& issue) const {
    const auto colon = issue.message.find(':');
    if (colon == std::string::npos || colon == 0) return {};
    const auto id = issue.message.substr(0, colon);
    std::optional<IssueTarget> found;
    for (const auto& info : types_) {
        auto* file = fileOf(info.name, id);
        if (!file || *file != issue.file) continue;
        if (found) return {};
        found = IssueTarget{info.name, id};
    }
    return found;
}

std::vector<Issue> RecordDb::issuesFor(std::string_view id, std::string_view typeName) const {
    std::vector<Issue> out;
    const auto* file = typeName.empty() ? nullptr : fileOf(typeName, id);
    if (!typeName.empty() && !file) return out;
    const std::string prefix = std::string(id) + ":";
    for (const Issue& i : issues_) {
        if ((!file || *file == i.file) && i.message.starts_with(prefix)) out.push_back(i);
    }
    return out;
}

} // namespace obskur::data
