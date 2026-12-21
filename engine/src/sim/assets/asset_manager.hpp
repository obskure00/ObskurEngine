#pragma once

// The asset manager (ARCHITECTURE.md §13.3, roadmap M4.1): typed, reference-counted handles to
// assets named by virtual paths, load groups, a placeholder for anything that fails to load
// (logged, never fatal), and decoding on worker threads (§7.1) with the results handed over on
// the main thread, where GL uploads happen.
//
// A type T becomes loadable by specialising AssetTraits<T>:
//
//     template <> struct AssetTraits<MyAsset> {
//         static constexpr const char* kName = "my asset";
//         // On a worker thread: build the asset from ctx.bytes (the file), reading any files it
//         // references through ctx.read. nullopt (after logging why) fails the load.
//         static std::optional<MyAsset> decode(LoadContext& ctx);
//         // What a failed (or still loading) asset reads as.
//         static MyAsset placeholder();
//     };
//
// Threads: handles, the manager and its callbacks belong to the main thread. Only decode runs on
// workers, and it must not touch anything but its LoadContext.

#include "core/job_system.hpp"
#include "sim/assets/image.hpp"
#include "sim/assets/vfs.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace obskur::assets {

using AssetId = std::uint32_t;
inline constexpr AssetId kNoAsset = ~AssetId{0};

enum class AssetState : std::uint8_t {
    Loading, // queued or decoding; reads as the placeholder
    Ready,   // decoded and handed over on the main thread
    Failed,  // missing or undecodable (logged); reads as the placeholder for good
};

// What a decoder sees on its worker thread.
struct LoadContext {
    std::string_view path;               // the asset's normalised virtual path
    std::span<const std::uint8_t> bytes; // the file's contents
    const Vfs* vfs = nullptr;
    // Every file the asset was built from besides its own, for hot reload (M4.7).
    std::vector<std::string> dependencies;

    // Reads a file the asset references, by a path relative to the asset's folder (as JSON files
    // name their images), and records it as a dependency. nullopt (logged) when missing.
    std::optional<std::vector<std::uint8_t>> read(std::string_view relative);
    // Like read, for an optional file: nullopt without logging when it is missing. It is still
    // recorded, so creating it later counts as a change (hot reload).
    std::optional<std::vector<std::uint8_t>> tryRead(std::string_view relative);
    // The virtual path `relative` resolves to from this asset, or nullopt if it leaves the root.
    std::optional<std::string> resolve(std::string_view relative) const;
};

template <class T>
struct AssetTraits; // specialise per asset type (see above)

class AssetManager;

// A reference-counted reference to an asset of any type. Copies add a reference; the asset is
// freed when the last one goes. Main thread only.
class AnyHandle {
public:
    AnyHandle() = default;
    AnyHandle(const AnyHandle& other);
    AnyHandle(AnyHandle&& other) noexcept;
    AnyHandle& operator=(const AnyHandle& other);
    AnyHandle& operator=(AnyHandle&& other) noexcept;
    ~AnyHandle();

    // The asset's slot id, unique among live assets of the manager (ids of freed assets are
    // reused). The engine keys the sprite image table by it (Sprite::image).
    AssetId id() const { return id_; }
    bool valid() const { return manager_ != nullptr; }
    explicit operator bool() const { return valid(); }
    AssetState state() const;
    bool loading() const { return state() == AssetState::Loading; }
    bool ready() const { return state() == AssetState::Ready; }
    bool failed() const { return state() == AssetState::Failed; }
    const std::string& path() const;
    // Drops this reference.
    void reset();

    friend bool operator==(const AnyHandle& a, const AnyHandle& b) {
        return a.manager_ == b.manager_ && a.id_ == b.id_;
    }

protected:
    AnyHandle(AssetManager* manager, AssetId id); // adds a reference

    AssetManager* manager_ = nullptr;
    AssetId id_ = kNoAsset;

    friend class AssetManager;
};

template <class T>
class Handle : public AnyHandle {
public:
    Handle() = default;

    // The asset; its type's placeholder while it loads or after it failed.
    const T& get() const;
    const T& operator*() const { return get(); }
    const T* operator->() const { return &get(); }

private:
    using AnyHandle::AnyHandle;
    friend class AssetManager;
};

struct AssetManagerDesc {
    // Decoding threads: negative picks a default for the machine (JobSystem), 0 decodes inline
    // when the load is requested, which makes tests deterministic.
    int workers = -1;
};

class AssetManager {
public:
    explicit AssetManager(AssetManagerDesc desc = {});
    // Waits for decodes in flight. Every handle must be gone by now (they point back here).
    ~AssetManager();

    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;

    Vfs& vfs() { return vfs_; }
    const Vfs& vfs() const { return vfs_; }

    // Starts loading `path` on a worker, or returns the asset already loaded (or loading) under
    // that path. The handle reads as the placeholder until update() hands the result over.
    template <class T>
    Handle<T> load(std::string_view path) {
        kinds_[typeid(T)] = kindName<T>();
        return Handle<T>(this, request(typeid(T), path, &decodeErased<T>));
    }
    // Loads `path` and waits for it: the handle is ready or failed on return.
    template <class T>
    Handle<T> loadNow(std::string_view path) {
        Handle<T> handle = load<T>(path);
        while (handle.loading()) waitAll();
        return handle;
    }
    // An asset made in memory (generated art, tests), ready at once. A later load of `name`
    // returns it while it lives. Replacing a file-backed asset retains its file binding.
    template <class T>
    Handle<T> add(std::string_view name, T value) {
        kinds_[typeid(T)] = kindName<T>();
        const auto id = insert(typeid(T), name, std::make_shared<const T>(std::move(value)));
        Handle<T> handle(this, id);
        fireReady(id);
        return handle;
    }

    // Main thread, once per frame: hands over every decode that finished. Each newly ready or
    // failed asset fires the onReady callbacks of its type. Counts only deliveries made by
    // this call. A listener can call waitAll() and drain the rest of the batch itself.
    std::size_t update();
    // Blocks until every load in flight has finished, then update().
    void waitAll();

    // Called on the main thread when an asset of type T becomes ready, fails (with the
    // placeholder) or is replaced (hot reload): the place for GL uploads. Listeners added
    // during dispatch start with the next notification. Clearing callbacks stops dispatch.
    // The value lives through the call, even if a listener replaces it. Subsequent listeners
    // receive only the replacement in that case. Callbacks must not throw.
    template <class T>
    void onReady(std::function<void(AssetId, const T&)> callback) {
        listeners_->ready[typeid(T)].push_back(
            [cb = std::move(callback)](AssetId id, const void* value) {
                cb(id, value ? *static_cast<const T*>(value) : placeholder<T>());
            });
    }
    // Called when the last handle to an asset of type T goes, before its id is reused.
    template <class T>
    void onRelease(std::function<void(AssetId)> callback) {
        listeners_->release[typeid(T)].push_back(std::move(callback));
    }
    // Drops every callback (an owner tearing down what they touch).
    void clearCallbacks();

    // Re-reads and decodes an asset in place (hot reload): its handles keep their id, read the
    // old value until update() hands the new one over, and onReady fires again. A failed reload
    // keeps the old value (logged). Returns false for an unknown id or an in-memory asset.
    bool reload(AssetId id);
    // The files an asset was built from (its own path first), as of its last decode.
    std::vector<std::string> files(AssetId id) const;
    // Hot reload (§13.3, roadmap M4.7): reloads every live, file-backed asset one of whose files
    // changed (modification time, or appeared or vanished) since its last decode, and returns
    // their ids. Assets still loading are skipped until they finish. Development builds call it
    // a few times a second (Engine).
    std::vector<AssetId> pollChanges();

    // The type's placeholder (AssetTraits<T>::placeholder(), built once).
    template <class T>
    static const T& placeholder() {
        static const T value = AssetTraits<T>::placeholder();
        return value;
    }

    template <class T>
    const T& get(AssetId id) const {
        const void* value = valueOf(id, typeid(T));
        return value ? *static_cast<const T*>(value) : placeholder<T>();
    }

    AssetState state(AssetId id) const;
    const std::string& path(AssetId id) const;
    std::uint32_t refCount(AssetId id) const;
    // Live assets (with at least one handle).
    std::size_t liveCount() const { return byPath_.size(); }
    // Registered ready and release callbacks across all asset types.
    std::size_t listenerCount() const;
    // Loads not yet handed over.
    std::size_t pendingCount() const { return pending_; }
    // Every live asset's id, in id order.
    std::vector<AssetId> liveIds() const;
    // The asset's type as AssetTraits names it ("image", "prefab", ...); "?" for an unknown id.
    const char* kind(AssetId id) const;
    // Whether the asset was made in memory (add): it has no file to reload.
    bool inMemory(AssetId id) const;

private:
    // AssetTraits<T>::kName, or "asset" for a type that names none.
    template <class T>
    static constexpr const char* kindName() {
        if constexpr (requires { AssetTraits<T>::kName; }) {
            return AssetTraits<T>::kName;
        } else {
            return "asset";
        }
    }

    using Value = std::shared_ptr<const void>;
    using Decode = Value (*)(LoadContext&);

    template <class T>
    static Value decodeErased(LoadContext& ctx) {
        std::optional<T> value = AssetTraits<T>::decode(ctx);
        if (!value) return nullptr;
        return std::make_shared<const T>(std::move(*value));
    }

    struct Slot {
        std::type_index type{typeid(void)};
        std::string path;
        Value value;
        Decode decode = nullptr; // null for in-memory assets
        std::vector<std::string> files;
        std::vector<std::int64_t> stamps; // files' modification times at the last decode (−1: none)
        bool inFlight = false; // a decode job has not been handed over yet
        std::uint32_t refs = 0;
        std::uint32_t generation = 0; // bumped on free and on reload, to drop stale results
        AssetState state = AssetState::Loading;
        bool live = false;
        bool reloading = false;
    };

    struct Done {
        AssetId id = kNoAsset;
        std::uint32_t generation = 0;
        Value value;
        std::vector<std::string> files;
        std::vector<std::int64_t> stamps;
    };

    AssetId request(std::type_index type, std::string_view path, Decode decode);
    AssetId insert(std::type_index type, std::string_view name, Value value);
    AssetId allocate(std::type_index type, std::string path);
    void submit(AssetId id);
    void addRef(AssetId id);
    void release(AssetId id);
    const void* valueOf(AssetId id, std::type_index type) const;
    const Slot* slot(AssetId id) const;
    void fireReady(AssetId id);

    Vfs vfs_;
    std::unordered_map<std::type_index, const char*> kinds_;
    std::vector<Slot> slots_;
    std::vector<AssetId> free_;
    std::map<std::pair<std::type_index, std::string>, AssetId> byPath_;
    // A dispatch holds the current listener set. Appending to a deque preserves the
    // active callable, and clearing swaps the whole set without destroying that callable.
    struct Listeners {
        std::unordered_map<std::type_index, std::deque<std::function<void(AssetId, const void*)>>>
            ready;
        std::unordered_map<std::type_index, std::deque<std::function<void(AssetId)>>> release;
    };
    std::shared_ptr<Listeners> listeners_ = std::make_shared<Listeners>();
    std::size_t pending_ = 0;

    std::mutex doneMutex_;
    std::list<Done> done_; // filled by workers under doneMutex_
    std::list<Done> deliveries_; // main thread, shared by nested calls to update()
    JobSystem jobs_; // last: its destructor finishes jobs that still push into done_

    friend class AnyHandle;
};

// A set of assets a scene needs (§13.3 "load groups"): it holds a reference to each, so they stay
// loaded while the group lives, and tells when all of them are in.
class LoadGroup {
public:
    explicit LoadGroup(AssetManager& manager) : manager_(&manager) {}

    template <class T>
    Handle<T> require(std::string_view path) {
        Handle<T> handle = manager_->load<T>(path);
        handles_.push_back(handle);
        return handle;
    }

    // No asset of the group is still loading.
    bool ready() const;
    // Assets that failed (they read as placeholders).
    std::size_t failedCount() const;
    // Finished assets over all assets, 1 for an empty group.
    float progress() const;
    std::size_t size() const { return handles_.size(); }
    // Drops the group's references.
    void clear() { handles_.clear(); }

private:
    AssetManager* manager_;
    std::vector<AnyHandle> handles_;
};

template <class T>
const T& Handle<T>::get() const {
    if (manager_ == nullptr) return AssetManager::placeholder<T>();
    return manager_->get<T>(id_);
}

// Images (PNG): decoded with stb_image on a worker; the placeholder is the magenta checker.
template <>
struct AssetTraits<Image> {
    static constexpr const char* kName = "image";
    static std::optional<Image> decode(LoadContext& ctx);
    static Image placeholder() { return placeholderImage(); }
};

} // namespace obskur::assets
