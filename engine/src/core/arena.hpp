#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace obskur {

// A bump allocator for memory that lives until the end of a frame (ARCHITECTURE.md §3
// invariant 6, §9.2). allocate() moves a pointer; reset() frees everything at once. Nothing is
// destroyed, so only trivially destructible types may be created in it.
//
// When a frame needs more than the current block, the arena adds a block from the heap. reset()
// then merges all blocks into one of their total size, so after the largest frame has been seen
// once, later frames allocate nothing from the heap.
class FrameArena {
public:
    static constexpr std::size_t kDefaultBlockSize = 64 * 1024;

    explicit FrameArena(std::size_t initialSize = kDefaultBlockSize);
    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;
    FrameArena(FrameArena&&) noexcept = default;
    FrameArena& operator=(FrameArena&&) noexcept = default;
    ~FrameArena() = default;

    // size bytes aligned to align (a power of two). size 0 returns a valid, unique-enough pointer.
    void* allocate(std::size_t size, std::size_t align = alignof(std::max_align_t));

    template <class T, class... Args>
    T* create(Args&&... args) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "FrameArena never runs destructors; use trivially destructible types");
        return ::new (allocate(sizeof(T), alignof(T))) T(std::forward<Args>(args)...);
    }

    // n value-initialised elements.
    template <class T>
    std::span<T> allocateArray(std::size_t n) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "FrameArena never runs destructors; use trivially destructible types");
        if (n > static_cast<std::size_t>(-1) / sizeof(T)) throw std::bad_array_new_length();
        T* p = static_cast<T*>(allocate(n * sizeof(T), alignof(T)));
        for (std::size_t i = 0; i < n; ++i) ::new (p + i) T();
        return {p, n};
    }

    // Frees every allocation of the frame. Keeps (and merges) the memory.
    void reset();

    // Bytes handed out since the last reset, including alignment padding.
    std::size_t used() const { return used_; }
    // Total bytes held in blocks.
    std::size_t capacity() const;
    // The largest used() seen at any reset or now.
    std::size_t highWater() const { return highWater_ > used_ ? highWater_ : used_; }
    std::size_t blockCount() const { return blocks_.size(); }
    // Blocks taken from the heap over the arena's lifetime.
    std::uint64_t heapAllocations() const { return heapAllocations_; }

private:
    struct Block {
        std::unique_ptr<std::byte[]> data;
        std::size_t size = 0;
    };

    void addBlock(std::size_t minSize);

    std::vector<Block> blocks_;
    std::size_t current_ = 0; // index of the block being filled
    std::size_t offset_ = 0; // bytes used in the current block
    std::size_t used_ = 0;
    std::size_t highWater_ = 0;
    std::uint64_t heapAllocations_ = 0;
};

} // namespace obskur
