#pragma once

// A bounded, lock-free single-producer single-consumer queue (ARCHITECTURE.md §7.1, §11): one
// thread pushes and one other thread pops. The queue owns its storage. Element operations
// may have their own costs. Capacity is a power of two with one slot left free. The game
// sends audio commands through one (roadmap M9.1).

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>
#include <utility>

namespace obskur {

template <class T, std::size_t Capacity>
class SpscQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
                  "SpscQueue capacity must be a power of two");

public:
    // A full queue leaves the caller's item available for retry, even when
    // passed with std::move. Copy lvalues as before.
    bool push(const T& value) { return push(T(value)); }
    bool push(T&& value) {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1) & (Capacity - 1);
        if (next == tail_.load(std::memory_order_acquire)) return false;
        slots_[head] = std::move(value);
        head_.store(next, std::memory_order_release);
        return true;
    }

    // Consumer: the oldest item, or nullopt when empty.
    std::optional<T> pop() {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return std::nullopt;
        std::optional<T> value(std::move(slots_[tail]));
        slots_[tail] = T{};
        tail_.store((tail + 1) & (Capacity - 1), std::memory_order_release);
        return value;
    }

    // Either side; exact only when the other side is idle.
    bool empty() const {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }
    std::size_t size() const {
        const std::size_t head = head_.load(std::memory_order_acquire);
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        return (head - tail) & (Capacity - 1);
    }
    static constexpr std::size_t capacity() { return Capacity - 1; }

private:
    // The two indices sit a cache line apart, so the threads do not contend for one line.
    // Padding rather than alignas: MSVC warns (C4324) about padding from an alignment.
    static constexpr std::size_t kLine = 64;
    std::array<T, Capacity> slots_{};
    std::atomic<std::size_t> head_{0}; // next slot to write (producer)
    char padHead_[kLine - sizeof(std::atomic<std::size_t>)]{};
    std::atomic<std::size_t> tail_{0}; // next slot to read (consumer)
    char padTail_[kLine - sizeof(std::atomic<std::size_t>)]{};
};

} // namespace obskur
