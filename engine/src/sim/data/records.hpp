#pragma once

// Game data records (ARCHITECTURE.md §15.2, roadmap M11.2, D17). A record type is a plain struct
// registered like a component:
//
//     struct Item { std::string id; std::string name; int price = 0; Ref<Item> upgrade; };
//     OBSKUR_RECORD(Item, id, name, price, upgrade)
//
// and given a folder: records.registerType<Item>("items"). Every data/items/*.json file holds any
// number of records by stable id:
//
//     { "item.iron_sword": { "name": "Iron sword", "price": 30, "upgrade": "item.steel_sword" },
//       "item.rusty_sword": { "base": "item.iron_sword", "name": "Rusty sword", "price": 5 } }
//
// "base" inherits every field of another record of the same type, then overrides. Fields are
// read through entt::meta like prefab fields (§7.2); Ref<T> fields name another record by id and
// are checked after loading. Problems come back as issues with file and line. A field named "id"
// receives the record's id.

#include "sim/scene/inspect.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/core/type_info.hpp>
#include <entt/meta/meta.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {
class AssetManager;
class Vfs;
} // namespace obskur::assets

namespace obskur::data {

// A typed reference to a record by id (empty: none).
template <class T>
struct Ref {
    std::string id;
    bool empty() const { return id.empty(); }
    bool operator==(const Ref&) const = default;
};

template <class T>
struct IsRef : std::false_type {};
template <class T>
struct IsRef<Ref<T>> : std::true_type {
    using Target = T;
};

// A problem found while loading or checking records: "data/items/a.json:12: ...".
struct Issue {
    std::string file;
    int line = 0; // 1-based; 0 when unknown
    std::string message;
    std::string text() const;
};

// One field of a record type as the macro declared it.
struct RecordField {
    std::string name;
    entt::id_type refTarget = 0; // a Ref<T> field: T's type hash
    // For Ref fields: a Ref<T> holding the id.
    entt::meta_any (*makeRef)(std::string) = nullptr;
    // For Ref fields: the id it holds.
    std::string (*refId)(const entt::meta_any&) = nullptr;
};

template <class T>
class RecordRegistrar {
public:
    RecordRegistrar(entt::meta_factory<T>& factory, std::vector<RecordField>& fields)
        : factory_(&factory), fields_(&fields) {}

    template <auto Member>
    void data(const char* name) {
        factory_->template data<Member>(name);
        RecordField f{.name = name, .refTarget = 0, .makeRef = nullptr, .refId = nullptr};
        using M = std::remove_cvref_t<decltype(std::declval<T&>().*Member)>;
        if constexpr (IsRef<M>::value) {
            f.refTarget = entt::type_hash<typename IsRef<M>::Target>::value();
            f.makeRef = [](std::string id) { return entt::meta_any{M{std::move(id)}}; };
            f.refId = [](const entt::meta_any& any) {
                const M* ref = any.try_cast<const M>();
                return ref != nullptr ? ref->id : std::string();
            };
        }
        fields_->push_back(std::move(f));
    }

private:
    entt::meta_factory<T>* factory_;
    std::vector<RecordField>* fields_;
};

template <class T>
concept ReflectedRecord = requires(T* p) {
    { obskurRecordName(p) };
};

// Where load reads record files: list(folder) gives the .json files of a virtual folder, and
// read(file) a file's text. The Database panel (M11.5) loads its unsaved edits through one.
struct RecordSource {
    std::function<std::vector<std::string>(std::string_view folder)> list;
    std::function<std::optional<std::string>(std::string_view file)> read;
    std::function<std::optional<std::int64_t>(std::string_view file)> modifiedTime; // optional
};

// A record type as the Database panel shows it.
struct RecordTypeInfo {
    std::string name;   // the C++ type's name ("Item")
    std::string folder; // under data/
    entt::id_type hash = 0;
    struct Field {
        std::string name;
        scene::FieldWidget widget = scene::FieldWidget::Other;
        const scene::EnumInfo* enumInfo = nullptr;
        scene::FieldValue defaultValue; // a default-constructed record's value
        std::string refType;            // a Ref<T> field: T's record type name
    };
    std::vector<Field> fields;
};

class Records {
public:
    // Registers T (declared with OBSKUR_RECORD) with its records in data/<folder>/.
    template <ReflectedRecord T>
    void registerType(std::string folder) {
        Type type;
        type.name = obskurRecordName(static_cast<T*>(nullptr));
        type.folder = std::move(folder);
        type.hash = entt::type_hash<T>::value();
        entt::meta_factory<T> factory{};
        factory.type(entt::hashed_string::value(type.name.c_str()), type.name.c_str());
        RecordRegistrar<T> registrar(factory, type.fields);
        obskurReflectRecord(static_cast<T*>(nullptr), registrar);
        type.meta = entt::resolve<T>();
        types_[type.hash] = std::move(type);
    }

    // Reads every registered type's files through vfs (replacing what was loaded), resolves
    // "base" chains and checks references. Returns the issues; records with errors of their own
    // are left out, the others load. Pointers from find() stay valid until the next load.
    std::vector<Issue> load(const assets::Vfs& vfs, assets::AssetManager* assets = nullptr);
    std::vector<Issue> load(const RecordSource& source, assets::AssetManager* assets = nullptr);
    // Whether load logs each issue as an error (tools that report them themselves turn it off).
    bool logIssues = true;
    // The registered types (by name), with their fields in declaration order.
    std::vector<RecordTypeInfo> types() const;
    // Loads again if a record file changed, appeared or vanished since the last load; returns
    // the changed files (empty: nothing to do). The issues of that load are in lastIssues().
    // With a validator, stage a complete candidate and publish only after validation.
    // Rejected files are retried on their next edit, with diagnostics in lastIssues().
    using ValidateReload =
        std::function<std::optional<std::string>(const Records&, const std::vector<std::string>&)>;
    std::vector<std::string> reloadChanged(const assets::Vfs& vfs,
                                           assets::AssetManager* assets = nullptr,
                                           const ValidateReload& validate = {});
    const std::vector<Issue>& lastIssues() const { return issues_; }

    template <class T>
    const T* find(std::string_view id) const {
        const entt::meta_any* any = findAny(entt::type_hash<T>::value(), id);
        return any != nullptr ? any->try_cast<const T>() : nullptr;
    }
    template <class T>
    const T* get(const Ref<T>& ref) const {
        return find<T>(ref.id);
    }
    // The ids of T's records, sorted.
    template <class T>
    std::vector<std::string> ids() const {
        return idsOf(entt::type_hash<T>::value());
    }
    // Where a record came from (for messages and the database editor).
    template <class T>
    std::optional<Issue> origin(std::string_view id) const {
        return originOf(entt::type_hash<T>::value(), id);
    }
    std::size_t size() const;

private:
    struct Record {
        entt::meta_any value;
        std::string file;
        int line = 0;
    };
    struct Type {
        std::string name;
        std::string folder;
        entt::id_type hash = 0;
        entt::meta_type meta;
        std::vector<RecordField> fields;
        std::map<std::string, Record, std::less<>> records;
    };
    const entt::meta_any* findAny(entt::id_type type, std::string_view id) const;
    std::vector<std::string> idsOf(entt::id_type type) const;
    std::optional<Issue> originOf(entt::id_type type, std::string_view id) const;

    std::map<entt::id_type, Type> types_;
    std::map<std::string, std::int64_t> stamps_; // record files and their times at the last load
    std::vector<Issue> issues_;
};

} // namespace obskur::data

#define OBSKUR_PP_RECORD_FIELD(T, member) registrar.template data<&T::member>(#member);

#define OBSKUR_RECORD(Type, ...)                                                                   \
    [[maybe_unused]] inline const char* obskurRecordName(Type*) {                                  \
        return #Type;                                                                              \
    }                                                                                              \
    [[maybe_unused]] inline void obskurReflectRecord(                                              \
        Type*, ::obskur::data::RecordRegistrar<Type>& registrar) {                                 \
        OBSKUR_PP_FOR_EACH(OBSKUR_PP_RECORD_FIELD, Type, __VA_ARGS__)                              \
    }
