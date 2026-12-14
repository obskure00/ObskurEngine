#pragma once

// FNV-1a, 64-bit: the hash behind replay checks (ARCHITECTURE.md §18.2 "Replays"). Not for hash
// tables or security; it is small, has no dependencies and gives the same value on every OS.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace obskur {

class Fnv1a64 {
public:
    static constexpr std::uint64_t kOffset = 0xcbf29ce484222325ULL;
    static constexpr std::uint64_t kPrime = 0x100000001b3ULL;

    void bytes(std::span<const std::uint8_t> data) {
        for (const std::uint8_t b : data) {
            hash_ ^= b;
            hash_ *= kPrime;
        }
    }
    // Little-endian, whatever the host.
    void u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            hash_ ^= (v >> (8 * i)) & 0xffu;
            hash_ *= kPrime;
        }
    }
    void u32(std::uint32_t v) { u64(v); }
    // The float's bits: −0 and +0 differ, which a replay check wants.
    void f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
    std::uint64_t value() const { return hash_; }

private:
    std::uint64_t hash_ = kOffset;
};

inline std::uint64_t fnv1a64(std::span<const std::uint8_t> data) {
    Fnv1a64 h;
    h.bytes(data);
    return h.value();
}

} // namespace obskur
