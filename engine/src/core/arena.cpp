#include "core/arena.hpp"
#include "core/profile.hpp"

#include "core/assert.hpp"

#include <algorithm>

namespace obskur {

FrameArena::FrameArena(std::size_t initialSize) {
    addBlock(std::max<std::size_t>(initialSize, 64));
}

void FrameArena::addBlock(std::size_t minSize) {
    OBSKUR_ZONE("Frame arena heap allocation");
    // Grow geometrically, so a frame that keeps growing adds few blocks.
    const std::size_t size = std::max(minSize, blocks_.empty() ? minSize : capacity());
    blocks_.push_back({std::make_unique_for_overwrite<std::byte[]>(size), size});
    ++heapAllocations_;
    OBSKUR_PLOT("Frame arena heap allocations", static_cast<std::int64_t>(heapAllocations_));
}

void* FrameArena::allocate(std::size_t size, std::size_t align) {
    OBSKUR_VERIFY(align != 0 && (align & (align - 1)) == 0, "alignment {} is not a power of two",
                  align);
    if (size == 0) size = 1;
    for (;;) {
        Block& block = blocks_[current_];
        const auto base = reinterpret_cast<std::uintptr_t>(block.data.get());
        const std::uintptr_t aligned =
            (base + offset_ + (align - 1)) & ~(std::uintptr_t(align) - 1);
        const std::size_t start = static_cast<std::size_t>(aligned - base);
        if (start <= block.size && size <= block.size - start) {
            used_ += (start - offset_) + size;
            offset_ = start + size;
            return block.data.get() + start;
        }
        // Does not fit: move to the next block, adding one when none is left.
        if (current_ + 1 == blocks_.size()) addBlock(size + align);
        ++current_;
        offset_ = 0;
    }
}

std::size_t FrameArena::capacity() const {
    std::size_t total = 0;
    for (const Block& block : blocks_) total += block.size;
    return total;
}

void FrameArena::reset() {
    highWater_ = std::max(highWater_, used_);
    if (blocks_.size() > 1) {
        // Merge into one block big enough for the whole frame, so the next frame fits in it.
        const std::size_t total = capacity();
        blocks_.clear();
        addBlock(total);
    }
    current_ = 0;
    offset_ = 0;
    used_ = 0;
}

} // namespace obskur
