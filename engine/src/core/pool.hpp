#pragma once

#include "core/assert.hpp"

#include <cstddef>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace obskur {

// A pool of T with stable addresses (ARCHITECTURE.md §3 invariant 6). Objects live in chunks of
// ChunkSize slots; destroyed slots go on a free list and are reused last-in, first-out, so a
// steady number of live objects allocates nothing after warm-up. Reuse order is deterministic.
template <class T, std::size_t ChunkSize = 64>
class ObjectPool {
    static_assert(ChunkSize > 0);

public:
    ObjectPool() = default;
    ObjectPool(const ObjectPool&) = delete;
    ObjectPool& operator=(const ObjectPool&) = delete;
    ObjectPool(ObjectPool&&) noexcept = default;
    ObjectPool& operator=(ObjectPool&&) noexcept = default;

    ~ObjectPool() { clear(); }

    template <class... Args>
    T* create(Args&&... args) {
        if (free_ == nullptr) addChunk();
        Slot* slot = free_;
        T* object = ::new (static_cast<void*>(slot->storage)) T(std::forward<Args>(args)...);
        free_ = slot->next; // after construction: a throwing constructor leaves the pool intact
        slot->live = true;
        ++size_;
        return object;
    }

    // Destroys an object created by this pool. nullptr is ignored.
    void destroy(T* object) {
        if (object == nullptr) return;
        Slot* slot = slotOf(object);
        OBSKUR_ASSERT(slot->live, "ObjectPool::destroy on a dead object");
        object->~T();
        slot->live = false;
        slot->next = free_;
        free_ = slot;
        --size_;
    }

    // Destroys every live object. Keeps the chunks.
    void clear() {
        free_ = nullptr;
        for (auto it = chunks_.rbegin(); it != chunks_.rend(); ++it) {
            for (std::size_t i = ChunkSize; i-- > 0;) {
                Slot& slot = (*it)[i];
                if (slot.live) {
                    std::launder(reinterpret_cast<T*>(slot.storage))->~T();
                    slot.live = false;
                }
                slot.next = free_;
                free_ = &slot;
            }
        }
        size_ = 0;
    }

    // Makes room for n live objects without further allocation.
    void reserve(std::size_t n) {
        while (capacity() < n) addChunk();
    }

    // Calls f(T&) for every live object in slot order.
    template <class F>
    void forEach(F&& f) {
        for (auto& chunk : chunks_) {
            for (std::size_t i = 0; i < ChunkSize; ++i) {
                if (chunk[i].live) f(*std::launder(reinterpret_cast<T*>(chunk[i].storage)));
            }
        }
    }

    std::size_t size() const { return size_; }
    std::size_t capacity() const { return chunks_.size() * ChunkSize; }
    std::size_t chunkCount() const { return chunks_.size(); }

private:
    struct Slot {
        alignas(T) unsigned char storage[sizeof(T)];
        Slot* next = nullptr;
        bool live = false;
    };

    static Slot* slotOf(T* object) {
        // storage is the first member, so the object's address is the slot's.
        return reinterpret_cast<Slot*>(reinterpret_cast<unsigned char*>(object));
    }

    void addChunk() {
        chunks_.push_back(std::make_unique<Slot[]>(ChunkSize));
        Slot* chunk = chunks_.back().get();
        // Link in reverse so slots are handed out in address order.
        for (std::size_t i = ChunkSize; i-- > 0;) {
            chunk[i].next = free_;
            free_ = &chunk[i];
        }
    }

    std::vector<std::unique_ptr<Slot[]>> chunks_;
    Slot* free_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace obskur
