#pragma once

// The Database panel's model (ARCHITECTURE.md §17, roadmap M11.5), free of ImGui so the unit
// tests cover it. It edits the record files themselves rather than the loaded records, so what
// a file says stays what it says: a record keeps only the fields it sets (the rest come from its
// base or the type's defaults), its base stays a base, and records keep their order in the file.
//
// Every edit applies to the in-memory documents at once; validate() loads the edited files
// through a copy of the registry and gives the issues (shown beside the fields they name), and
// save() writes the changed files (two-space JSON, one record per key, fields in the order they
// were set) and loads the real registry again. A file that is saved twice without edits in
// between is written byte for byte the same.

#include "sim/data/records.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {
class Vfs;
}

namespace obskur::data {

class RecordDb {
public:
    // A project grammar identifies the reference tokens inside a string field.
    // The returned byte spans are relative to the field, in ascending order.
    struct Token {
        std::string folder;
        std::size_t offset, length;
    };
    using Parser = std::function<std::vector<Token>(std::string_view folder, std::string_view field,
                                                    std::string_view text)>;
    struct Grammar {
        Parser parse;
        std::function<bool(std::string_view folder)> canRename;
        std::function<bool(std::string_view folder, std::string_view field, std::string_view value)>
            validReplacement;
    };
    struct Link {
        std::string type, id, field, targetType, target;
        std::size_t offset;
        bool operator==(const Link&) const = default;
    };
    // Each authored reference appears once, at the defining record.
    std::vector<Link> links() const;
    bool retarget(const Link& link, std::string_view target, std::string* error = nullptr);
    struct Change {
        std::string file, before, after;
        bool operator==(const Change&) const = default;
    };
    struct Rename {
        std::string type, from, to;
        std::vector<Change> changes;
        std::vector<std::string> manual;
        bool operator==(const Rename&) const = default;
    };
    std::optional<Rename> previewRename(std::string_view type, std::string_view from,
                                        std::string_view to, std::string* error = nullptr) const;
    bool applyRename(const Rename& plan, std::string* error = nullptr);
    bool undoRename(std::string* error = nullptr);
    const Rename* lastRename() const { return last_ ? &*last_ : nullptr; }

    // Reads through the VFS. Batch saves only write inside the project mount and
    // require hard links. Reopen after external record edits.
    RecordDb(Records& records, const assets::Vfs& vfs, std::filesystem::path writeRoot,
             Grammar grammar = {});

    // Reads every registered type's files again, dropping unsaved edits.
    void open();
    const std::vector<RecordTypeInfo>& types() const { return types_; }
    const RecordTypeInfo* type(std::string_view name) const;

    struct Entry {
        std::string id;
        std::string file;
        std::string base; // empty: none
    };
    // The records of a type in file order, those matching filter (case-insensitive, in the id,
    // the base or any field's text) when it is not empty.
    std::vector<Entry> list(std::string_view type, std::string_view filter = {}) const;
    bool contains(std::string_view type, std::string_view id) const;

    // A field's value: the record's own, else its base chain's, else the type's default.
    // own (when given) tells whether the record sets it itself.
    std::optional<scene::FieldValue> value(std::string_view type, std::string_view id,
                                           std::string_view field, bool* own = nullptr) const;
    std::string base(std::string_view type, std::string_view id) const;

    // Edits; each returns false (with a reason) and changes nothing when it cannot apply.
    // create: a record with no fields, in file (empty: data/<folder>/<id>.json).
    bool create(std::string_view type, std::string_view id, std::string_view file = {},
                std::string* error = nullptr);
    // duplicate: a copy of the record's own fields and base, after it in its file.
    bool duplicate(std::string_view type, std::string_view from, std::string_view id,
                   std::string* error = nullptr);
    // inherit: a record whose base is `base`, after it in its file.
    bool inherit(std::string_view type, std::string_view base, std::string_view id,
                 std::string* error = nullptr);
    bool remove(std::string_view type, std::string_view id);
    bool setField(std::string_view type, std::string_view id, std::string_view field,
                  const scene::FieldValue& value, std::string* error = nullptr);
    // Removes the record's own value, so the base's or the default shows again.
    bool resetField(std::string_view type, std::string_view id, std::string_view field);
    // An empty base removes it.
    bool setBase(std::string_view type, std::string_view id, std::string_view base,
                 std::string* error = nullptr);

    // Loads the edited documents through a copy of the registry; the issues, also kept for
    // issuesFor().
    const std::vector<Issue>& validate();
    // Load the unsaved documents for editor previews. Updates validation
    // issues and returns a detached registry only on success.
    std::optional<Records> snapshot();
    const std::vector<Issue>& issues() const { return issues_; }
    struct IssueTarget {
        std::string type, id;
    };
    // Only link a diagnostic to a form when both record ID and source file match.
    std::optional<IssueTarget> issueTarget(const Issue& issue) const;
    std::vector<Issue> issuesFor(std::string_view id, std::string_view type = {}) const;

    bool dirty() const { return !dirty_.empty(); }
    const std::set<std::string>& dirtyFiles() const { return dirty_; }
    // Writes the changed files and loads the registry again; returns the files written. A file
    // whose records were all removed is written as {}.
    std::vector<std::string> save(std::string* error = nullptr);
    // A file as save() writes it.
    std::string fileText(std::string_view file) const;

private:
    using Json = nlohmann::ordered_json;
    struct Doc {
        Json json = Json::object(); // id → own fields, in file order
    };
    // The file of a record of a type, or null.
    const std::string* fileOf(std::string_view type, std::string_view id) const;
    Json* fieldsOf(std::string_view type, std::string_view id);
    const Json* fieldsOf(std::string_view type, std::string_view id) const;
    bool insertAfter(std::string_view type, std::string_view after, std::string_view id,
                     Json fields, std::string* error);
    bool checkNewId(std::string_view type, std::string_view id, std::string* error) const;

    bool current(std::string* error) const;
    Grammar grammar_;
    std::optional<Rename> last_;
    std::set<std::string> previousDirty_;
    std::map<std::string, std::string, std::less<>> originals_;
    void install(const Rename& plan, bool undo);
    Records* records_;
    const assets::Vfs* vfs_;
    std::filesystem::path writeRoot_;
    std::vector<RecordTypeInfo> types_;
    std::map<std::string, Doc, std::less<>> docs_; // file → document
    // type → id → file, for every record in the documents.
    std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> index_;
    std::set<std::string> dirty_;
    std::vector<Issue> issues_;
};

// A field value as JSON (numbers whole for Int widgets) and back.
nlohmann::ordered_json recordFieldToJson(const scene::FieldValue& v, scene::FieldWidget widget);
std::optional<scene::FieldValue> recordFieldFromJson(const nlohmann::ordered_json& j);

} // namespace obskur::data
