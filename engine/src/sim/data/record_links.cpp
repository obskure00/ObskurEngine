#include "sim/data/record_db.hpp"

#include "sim/assets/vfs.hpp"
#include <algorithm>
#include <tuple>

namespace obskur::data {
namespace {
bool fail(std::string* error, std::string why) {
    if (error) *error = std::move(why);
    return false;
}

// Scripts can construct identifiers at run time, so include even files with
// no literal occurrence. No source or compiled Ink is rewritten.
std::vector<std::string> manualFiles(const std::filesystem::path& project) {
    namespace fs = std::filesystem;
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(project, ec), end; !ec && it != end;
         it.increment(ec)) {
        const auto& path = it->path();
        if (it->is_symlink(ec) || path.filename().generic_u8string().starts_with(u8".") ||
            path.filename() == "build") {
            it.disable_recursion_pending();
            continue;
        }
        auto utf8 = path.lexically_relative(project).generic_u8string();
        std::string file(utf8.begin(), utf8.end());
        if (file.ends_with(".lua") || file.ends_with(".ink") || file.ends_with(".ink.json"))
            files.push_back(file);
    }
    if (ec) files.push_back("Incomplete scan - inspect project scripts manually");
    std::ranges::sort(files);
    return files;
}
} // namespace

std::vector<RecordDb::Link> RecordDb::links() const {
    std::vector<Link> result;
    for (const auto& info : types_) {
        for (const auto& [id, file] : index_.at(info.name)) {
            const auto& fields = docs_.at(file).json.at(id);
            for (const auto& [key, v] : fields.items()) {
                if (!v.is_string()) continue;
                const auto& text = v.get_ref<const std::string&>();
                if (text.empty()) continue;
                if (key == "base") {
                    result.push_back({info.name, id, key, info.name, text, 0});
                    continue;
                }
                auto field = std::ranges::find(info.fields, key, &RecordTypeInfo::Field::name);
                if (field == info.fields.end()) continue;
                if (!field->refType.empty()) {
                    result.push_back({info.name, id, key, field->refType, text, 0});
                    continue;
                }
                if (!grammar_.parse) continue;
                std::size_t end = 0;
                for (const auto& token : grammar_.parse(info.folder, key, text)) {
                    const auto target =
                        std::ranges::find(types_, token.folder, &RecordTypeInfo::folder);
                    if (target == types_.end() || token.offset < end ||
                        token.offset >= text.size() || !token.length ||
                        token.length > text.size() - token.offset)
                        continue;
                    result.push_back({info.name, id, key, target->name,
                                      text.substr(token.offset, token.length), token.offset});
                    end = token.offset + token.length;
                }
            }
        }
    }
    return result;
}

bool RecordDb::retarget(const Link& link, std::string_view target, std::string* error) {
    if (!contains(link.targetType, target)) return fail(error, "Unknown target");
    const auto current = links();
    if (std::ranges::find(current, link) == current.end()) return fail(error, "Reference changed");
    if (link.field == "base") return setBase(link.type, link.id, target, error);
    auto changed = *this;
    auto& value = changed.fieldsOf(link.type, link.id)->at(link.field).get_ref<std::string&>();
    value.replace(link.offset, link.target.size(), target);
    if (grammar_.validReplacement &&
        !grammar_.validReplacement(type(link.type)->folder, link.field, value))
        return fail(error, "Invalid replacement for " + link.field);
    Link expected = link;
    expected.target = target;
    const auto after = changed.links();
    if (std::ranges::find(after, expected) == after.end())
        return fail(error, "Reserved identifier");
    return setField(link.type, link.id, link.field, scene::FieldValue::ofText(value), error);
}

std::optional<RecordDb::Rename> RecordDb::previewRename(std::string_view kind,
                                                        std::string_view from, std::string_view to,
                                                        std::string* error) const {
    auto reject = [&](std::string why) -> std::optional<Rename> {
        fail(error, std::move(why));
        return std::nullopt;
    };
    auto* source = fileOf(kind, from);
    if (!source) return reject("Select an existing record");
    if (!checkNewId(kind, to, error)) return std::nullopt;
    if (grammar_.canRename && !grammar_.canRename(type(kind)->folder))
        return reject("Quest IDs and qualified stage keys must be edited together");
    // A reference supplied only by a C++ default cannot be renamed in
    // JSON. Ask for an explicit value on each root that depends on it.
    for (const auto& owner : types_) {
        for (const auto& field : owner.fields) {
            const auto& text = field.defaultValue.text;
            if (text.empty()) continue;
            bool refers = field.refType == kind && text == from;
            if (field.refType.empty() && grammar_.parse) {
                for (const auto& token : grammar_.parse(owner.folder, field.name, text))
                    if (token.folder == type(kind)->folder && token.offset < text.size() &&
                        token.length == from.size() &&
                        text.compare(token.offset, token.length, from) == 0)
                        refers = true;
            }
            if (!refers) continue;
            for (const auto& entry : list(owner.name))
                if (entry.base.empty() && !fieldsOf(owner.name, entry.id)->contains(field.name))
                    return reject("Set " + owner.name + " " + entry.id + "." + field.name +
                                  " explicitly before renaming its default");
        }
    }
    if (!current(error)) return std::nullopt;
    Rename plan{std::string(kind), std::string(from), std::string(to), {}, {}};
    RecordDb staged = *this;
    if (!staged.validate().empty()) return reject(staged.issues_.front().text());
    auto original = links();
    // Work backwards so earlier offsets in the same string stay valid.
    for (auto it = original.rbegin(); it != original.rend(); ++it) {
        if (it->targetType != kind || it->target != from) continue;
        auto& value = staged.fieldsOf(it->type, it->id)->at(it->field).get_ref<std::string&>();
        value.replace(it->offset, from.size(), to);
    }
    // ordered_json preserves field order, including unrecognised project fields.
    auto& doc = staged.docs_.at(*source).json;
    Json renamed = Json::object();
    for (const auto& [key, value] : doc.items()) {
        if (key == to) return reject("Target key already exists");
        renamed[key == from ? plan.to : key] = value;
    }
    doc = std::move(renamed);
    auto& index = staged.index_.at(plan.type);
    index.erase(plan.from);
    index.emplace(plan.to, *source);
    // Compare the entire relationship graph, ignoring offsets that changed
    // with the replacement length. A reserved token must never silently
    // turn an item reward into an XP grant or flag.
    for (auto& link : original) {
        if (link.type == kind && link.id == from) link.id = to;
        if (link.targetType == kind && link.target == from) link.target = to;
    }
    auto normalized = [](std::vector<Link> edges) {
        for (auto& edge : edges) edge.offset = 0;
        std::ranges::sort(edges, [](const Link& a, const Link& b) {
            return std::tie(a.type, a.id, a.field, a.targetType, a.target) <
                   std::tie(b.type, b.id, b.field, b.targetType, b.target);
        });
        return edges;
    };
    if (normalized(std::move(original)) != normalized(staged.links()))
        return reject("The replacement changes reference semantics");
    if (!staged.validate().empty()) return reject(staged.issues_.front().text());
    for (const auto& [file, d] : docs_) {
        if (d.json != staged.docs_.at(file).json)
            plan.changes.push_back({file, fileText(file), staged.fileText(file)});
    }
    plan.manual = manualFiles(writeRoot_);
    return plan;
}

void RecordDb::install(const Rename& plan, bool undo) {
    auto& index = index_.at(plan.type);
    auto node = index.extract(undo ? plan.to : plan.from);
    node.key() = undo ? plan.from : plan.to;
    index.insert(std::move(node));
    for (auto& change : plan.changes) {
        docs_.at(change.file).json = Json::parse(undo ? change.before : change.after);
        if (undo && !previousDirty_.contains(change.file))
            dirty_.erase(change.file);
        else
            dirty_.insert(change.file);
    }
}

bool RecordDb::applyRename(const Rename& plan, std::string* error) {
    auto fresh = previewRename(plan.type, plan.from, plan.to, error);
    if (!fresh) return false;
    if (*fresh != plan) return fail(error, "The preview changed. Preview the rename again.");
    RecordDb staged = *this;
    staged.previousDirty_ = dirty_;
    staged.install(plan, false);
    staged.last_ = plan;
    staged.validate();
    // Keep the address of the type metadata stable for the open editor form.
    docs_.swap(staged.docs_);
    index_.swap(staged.index_);
    dirty_.swap(staged.dirty_);
    previousDirty_.swap(staged.previousDirty_);
    last_.swap(staged.last_);
    issues_.swap(staged.issues_);
    return true;
}

bool RecordDb::undoRename(std::string* error) {
    if (!last_) return fail(error, "No pending rename");
    if (contains(last_->type, last_->from)) return fail(error, "Original id now in use");
    for (auto& change : last_->changes)
        if (fileText(change.file) != change.after)
            return fail(error, "The affected records have changed");
    auto staged = *this;
    staged.install(*last_, true);
    if (!staged.validate().empty()) return fail(error, staged.issues_.front().text());
    docs_.swap(staged.docs_);
    index_.swap(staged.index_);
    dirty_.swap(staged.dirty_);
    issues_.swap(staged.issues_);
    last_.reset();
    previousDirty_.clear();
    return true;
}
} // namespace obskur::data
