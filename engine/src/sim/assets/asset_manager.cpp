#include "sim/assets/asset_manager.hpp"
#include "core/profile.hpp"

#include "core/assert.hpp"
#include "core/log.hpp"

#include <algorithm>
#include <exception>

namespace obskur::assets {

// --- LoadContext -------------------------------------------------------------------------------

std::optional<std::string> LoadContext::resolve(std::string_view relative) const {
    return resolveRelative(path, relative);
}

std::optional<std::vector<std::uint8_t>> LoadContext::read(std::string_view relative) {
    const auto target = resolve(relative);
    if (!target) {
        log::error("{}: '{}' leaves the asset root", path, relative);
        return std::nullopt;
    }
    dependencies.push_back(*target);
    if (vfs == nullptr) return std::nullopt;
    return vfs->read(*target);
}

std::optional<std::vector<std::uint8_t>> LoadContext::tryRead(std::string_view relative) {
    const auto target = resolve(relative);
    if (!target) return std::nullopt;
    dependencies.push_back(*target);
    if (vfs == nullptr || !vfs->exists(*target)) return std::nullopt;
    return vfs->read(*target);
}

// --- AnyHandle ---------------------------------------------------------------------------------

AnyHandle::AnyHandle(AssetManager* manager, AssetId id) {
    if (manager == nullptr || id == kNoAsset) return;
    manager_ = manager;
    id_ = id;
    manager_->addRef(id_);
}

AnyHandle::AnyHandle(const AnyHandle& other) : AnyHandle(other.manager_, other.id_) {}

AnyHandle::AnyHandle(AnyHandle&& other) noexcept
    : manager_(std::exchange(other.manager_, nullptr)), id_(std::exchange(other.id_, kNoAsset)) {}

AnyHandle& AnyHandle::operator=(const AnyHandle& other) {
    if (this != &other) {
        AnyHandle copy(other);
        *this = std::move(copy);
    }
    return *this;
}

AnyHandle& AnyHandle::operator=(AnyHandle&& other) noexcept {
    if (this != &other) {
        reset();
        manager_ = std::exchange(other.manager_, nullptr);
        id_ = std::exchange(other.id_, kNoAsset);
    }
    return *this;
}

AnyHandle::~AnyHandle() {
    reset();
}

void AnyHandle::reset() {
    auto* manager = std::exchange(manager_, nullptr);
    const auto id = std::exchange(id_, kNoAsset);
    if (manager) manager->release(id);
}

AssetState AnyHandle::state() const {
    return manager_ ? manager_->state(id_) : AssetState::Failed;
}

const std::string& AnyHandle::path() const {
    static const std::string none;
    return manager_ ? manager_->path(id_) : none;
}

// --- AssetManager ------------------------------------------------------------------------------

AssetManager::AssetManager(AssetManagerDesc desc) : jobs_(desc.workers) {}

AssetManager::~AssetManager() {
    jobs_.waitIdle();
    if (!byPath_.empty()) {
        log::warn("assets: {} asset(s) still referenced when the manager was destroyed",
                  byPath_.size());
    }
}

const char* AssetManager::kind(AssetId id) const {
    const Slot* s = slot(id);
    if (s == nullptr) return "?";
    const auto it = kinds_.find(s->type);
    return it == kinds_.end() ? "?" : it->second;
}

bool AssetManager::inMemory(AssetId id) const {
    const Slot* s = slot(id);
    return s != nullptr && s->decode == nullptr;
}

AssetId AssetManager::allocate(std::type_index type, std::string path) {
    AssetId id;
    if (!free_.empty()) {
        id = free_.back();
        free_.pop_back();
    } else {
        id = static_cast<AssetId>(slots_.size());
        slots_.emplace_back();
    }
    Slot& s = slots_[id];
    s.type = type;
    s.path = std::move(path);
    s.value.reset();
    s.decode = nullptr;
    s.files.clear();
    s.stamps.clear();
    s.inFlight = false;
    s.refs = 0;
    s.state = AssetState::Loading;
    s.live = true;
    s.reloading = false;
    byPath_[{type, s.path}] = id;
    return id;
}

AssetId AssetManager::request(std::type_index type, std::string_view path, Decode decode) {
    const auto normal = normalizePath(path);
    const std::string key = normal ? *normal : std::string(path);
    if (const auto it = byPath_.find({type, key}); it != byPath_.end()) return it->second;

    const AssetId id = allocate(type, key);
    Slot& s = slots_[id];
    s.decode = decode;
    if (!normal) {
        log::error("assets: invalid path '{}'; using the placeholder", path);
        // Fired at the next update(), like any other result, so callbacks run in one place.
        const std::lock_guard lock(doneMutex_);
        done_.push_back({id, s.generation, nullptr, {}, {}});
        ++pending_;
        return id;
    }
    submit(id);
    return id;
}

AssetId AssetManager::insert(std::type_index type, std::string_view name, Value value) {
    const auto normal = normalizePath(name);
    std::string key = normal ? *normal : std::string(name);
    if (const auto it = byPath_.find({type, key}); it != byPath_.end()) {
        // Replace the value in place, as a reload would.
        Slot& s = slots_[it->second];
        s.value = std::move(value);
        s.state = AssetState::Ready;
        ++s.generation;
        // A superseded job will never publish its watch list or clear the loading flags.
        // Watch the file and any known dependencies from the time of this replacement.
        if (s.inFlight) {
            s.inFlight = false;
            s.reloading = false;
            if (s.files.empty()) s.files.push_back(s.path);
            s.stamps.clear();
            for (const auto& file : s.files) {
                s.stamps.push_back(vfs_.modifiedTime(file).value_or(-1));
            }
        }
        return it->second;
    }
    const AssetId id = allocate(type, std::move(key));
    Slot& s = slots_[id];
    s.value = std::move(value);
    s.state = AssetState::Ready;
    return id;
}

void AssetManager::submit(AssetId id) {
    Slot& s = slots_[id];
    ++pending_;
    s.inFlight = true;
    const Decode decode = s.decode;
    const std::uint32_t generation = s.generation;
    jobs_.submit([this, id, generation, decode, path = s.path] {
        OBSKUR_ZONE("Asset read and decode");
#ifdef OBSKUR_TRACY
        ZoneText(path.data(), std::min<std::size_t>(path.size(), 1024));
#endif
        LoadContext ctx;
        ctx.path = path;
        ctx.vfs = &vfs_;
        Done done{id, generation, nullptr, {path}, {}};
        // The asset's own time is taken before it is read, so a save during the read is seen
        // as a change by the next poll.
        const std::int64_t ownStamp = vfs_.modifiedTime(path).value_or(-1);
        if (const auto bytes = vfs_.read(path)) {
            ctx.bytes = *bytes;
            // A decoder failure must still post a completion, including on worker threads.
            try {
                done.value = decode(ctx);
                if (!done.value) log::error("assets: cannot decode {}", path);
            } catch (const std::exception& error) {
                log::error("assets: cannot decode {}: {}", path, error.what());
            } catch (...) {
                log::error("assets: unknown exception decoding {}", path);
            }
        }
        done.files.insert(done.files.end(), ctx.dependencies.begin(), ctx.dependencies.end());
        done.stamps.push_back(ownStamp);
        for (std::size_t i = 1; i < done.files.size(); ++i) {
            done.stamps.push_back(vfs_.modifiedTime(done.files[i]).value_or(-1));
        }
        const std::lock_guard lock(doneMutex_);
        done_.push_back(std::move(done));
    });
}

std::size_t AssetManager::update() {
    OBSKUR_ZONE("Asset finalize");
    {
        const std::lock_guard lock(doneMutex_);
        deliveries_.splice(deliveries_.end(), done_);
    }
    std::size_t handed = 0;
    while (!deliveries_.empty()) {
        // A listener can synchronously load another file from the same batch.
        Done done = std::move(deliveries_.front());
        deliveries_.pop_front();
        --pending_;
        if (done.id >= slots_.size()) continue;
        Slot& s = slots_[done.id];
        // Freed (or reloaded again) since the job started: the result is stale.
        if (!s.live || s.generation != done.generation) continue;
        s.inFlight = false;
        if (!done.files.empty()) {
            s.files = std::move(done.files);
            s.stamps = std::move(done.stamps);
        }
        if (s.reloading) {
            s.reloading = false;
            if (!done.value) {
                log::error("assets: reloading {} failed; keeping the old version", s.path);
                continue;
            }
            s.value = std::move(done.value);
            s.state = AssetState::Ready;
            log::info("assets: reloaded {}", s.path);
        } else if (done.value) {
            s.value = std::move(done.value);
            s.state = AssetState::Ready;
        } else {
            s.state = AssetState::Failed;
            log::warn("assets: {} failed to load; using the placeholder", s.path);
        }
        const AnyHandle pin(this, done.id);
        fireReady(done.id);
        ++handed;
    }
    return handed;
}

void AssetManager::waitAll() {
    OBSKUR_ZONE("Wait for assets");
    jobs_.waitIdle();
    update();
}

void AssetManager::fireReady(AssetId id) {
    const auto listeners = listeners_;
    const auto it = listeners->ready.find(slots_[id].type);
    if (it == listeners->ready.end()) return;
    const auto& callbacks = it->second;
    const Value value = slots_[id].value;
    const auto count = callbacks.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (listeners != listeners_ || slots_[id].value != value) break;
        callbacks[i](id, value.get());
    }
}

void AssetManager::clearCallbacks() {
    listeners_ = std::make_shared<Listeners>();
}

bool AssetManager::reload(AssetId id) {
    if (id >= slots_.size() || !slots_[id].live || slots_[id].decode == nullptr) return false;
    Slot& s = slots_[id];
    ++s.generation; // drops a result still in flight
    s.reloading = s.state == AssetState::Ready;
    submit(id);
    return true;
}

std::vector<AssetId> AssetManager::pollChanges() {
    std::vector<AssetId> changed;
    for (AssetId id = 0; id < slots_.size(); ++id) {
        Slot& s = slots_[id];
        if (!s.live || s.decode == nullptr || s.inFlight || s.files.empty()) continue;
        bool differs = false;
        for (std::size_t i = 0; i < s.files.size() && !differs; ++i) {
            const std::int64_t now = vfs_.modifiedTime(s.files[i]).value_or(-1);
            differs = i >= s.stamps.size() || now != s.stamps[i];
        }
        if (!differs) continue;
        reload(id);
        changed.push_back(id);
    }
    return changed;
}

std::vector<std::string> AssetManager::files(AssetId id) const {
    const Slot* s = slot(id);
    if (s == nullptr) return {};
    if (s->files.empty()) return {s->path};
    return s->files;
}

void AssetManager::addRef(AssetId id) {
    OBSKUR_ASSERT(id < slots_.size() && slots_[id].live, "addRef on a dead asset");
    ++slots_[id].refs;
}

void AssetManager::release(AssetId id) {
    if (id >= slots_.size() || !slots_[id].live) return;
    OBSKUR_ASSERT(slots_[id].refs > 0, "asset released more often than referenced");
    if (--slots_[id].refs > 0) return;
    // A release listener may acquire the same path or grow slots_. Reserve the old id
    // until dispatch completes, but remove it from lookup before calling out.
    const auto type = slots_[id].type;
    byPath_.erase({type, slots_[id].path});
    const auto listeners = listeners_;
    if (const auto it = listeners->release.find(type); it != listeners->release.end()) {
        const auto& callbacks = it->second;
        const auto count = callbacks.size();
        for (std::size_t i = 0; i < count && listeners == listeners_; ++i) callbacks[i](id);
    }
    Slot& s = slots_[id];
    const Value retired = std::move(s.value);
    s.files.clear();
    s.live = false;
    s.reloading = false;
    ++s.generation;
    free_.push_back(id);
}

const AssetManager::Slot* AssetManager::slot(AssetId id) const {
    if (id >= slots_.size() || !slots_[id].live) return nullptr;
    return &slots_[id];
}

const void* AssetManager::valueOf(AssetId id, std::type_index type) const {
    const Slot* s = slot(id);
    if (s == nullptr || s->type != type) return nullptr;
    return s->value.get();
}

AssetState AssetManager::state(AssetId id) const {
    const Slot* s = slot(id);
    return s ? s->state : AssetState::Failed;
}

const std::string& AssetManager::path(AssetId id) const {
    static const std::string none;
    const Slot* s = slot(id);
    return s ? s->path : none;
}

std::uint32_t AssetManager::refCount(AssetId id) const {
    const Slot* s = slot(id);
    return s ? s->refs : 0;
}

std::size_t AssetManager::listenerCount() const {
    std::size_t count = 0;
    for (const auto& [type, callbacks] : listeners_->ready) count += callbacks.size();
    for (const auto& [type, callbacks] : listeners_->release) count += callbacks.size();
    return count;
}

std::vector<AssetId> AssetManager::liveIds() const {
    std::vector<AssetId> ids;
    for (AssetId id = 0; id < slots_.size(); ++id) {
        if (slots_[id].live) ids.push_back(id);
    }
    return ids;
}

// --- LoadGroup ---------------------------------------------------------------------------------

bool LoadGroup::ready() const {
    return std::none_of(handles_.begin(), handles_.end(),
                        [](const AnyHandle& h) { return h.loading(); });
}

std::size_t LoadGroup::failedCount() const {
    return static_cast<std::size_t>(std::count_if(handles_.begin(), handles_.end(),
                                                  [](const AnyHandle& h) { return h.failed(); }));
}

float LoadGroup::progress() const {
    if (handles_.empty()) return 1.0f;
    const auto done = std::count_if(handles_.begin(), handles_.end(),
                                    [](const AnyHandle& h) { return !h.loading(); });
    return static_cast<float>(done) / static_cast<float>(handles_.size());
}

// --- Images ------------------------------------------------------------------------------------

std::optional<Image> AssetTraits<Image>::decode(LoadContext& ctx) {
    return decodePng(ctx.bytes, ctx.path);
}

} // namespace obskur::assets
