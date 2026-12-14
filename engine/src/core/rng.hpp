#pragma once

#include <cstdint>

namespace obskur {

// Seeded random numbers for the simulation (ARCHITECTURE.md §3 invariant 5): PCG32 (XSH RR,
// O'Neill 2014), 64-bit state and a selectable stream. Every operation uses integer maths or
// exactly rounded floating-point operations, so a seed gives the same numbers on every compiler,
// standard library and operating system. std::uniform_*_distribution is not used for that reason:
// its algorithm differs between standard libraries.
class Rng {
public:
    // Seeds like pcg32_srandom_r(seed, stream). Different streams give independent sequences.
    explicit Rng(std::uint64_t seed = 0x853c49e6748fea9bULL,
                 std::uint64_t stream = 0xda3e39cb94b95bdbULL);

    // The next 32 random bits.
    std::uint32_t nextU32();
    // Two outputs, high word first.
    std::uint64_t nextU64();
    // Uniform in [0, bound) without modulo bias (rejection). bound 0 returns 0.
    std::uint32_t below(std::uint32_t bound);
    // Uniform in [lo, hi], both inclusive. lo > hi swaps them.
    std::int32_t range(std::int32_t lo, std::int32_t hi);
    // Uniform in [0, 1) with 24 random bits (every value exactly representable).
    float nextFloat();
    // Uniform in [0, 1) with 53 random bits.
    double nextDouble();
    // Uniform in [lo, hi).
    float uniform(float lo, float hi);
    // True with probability p (p ≤ 0 never, p ≥ 1 always).
    bool chance(float p);

    // A generator on a stream derived from this one and salt, for subsystems that must not shift
    // each other's sequences (spawning one more particle must not change the loot table).
    // Advances this generator by one step.
    Rng fork(std::uint64_t salt);

    // Jumps ahead (or back, with delta wrapping) by delta outputs in O(log delta).
    void advance(std::uint64_t delta);

    // Raw state, for snapshots and replays.
    std::uint64_t state() const { return state_; }
    std::uint64_t increment() const { return inc_; }
    static Rng fromState(std::uint64_t state, std::uint64_t increment);

    friend bool operator==(const Rng&, const Rng&) = default;

private:
    struct Raw {};
    Rng(Raw, std::uint64_t state, std::uint64_t increment) : state_(state), inc_(increment | 1u) {}

    std::uint64_t state_ = 0;
    std::uint64_t inc_ = 1;
};

// SplitMix64: a stateless 64-bit mixer, for hashing seeds and ids into well-spread values.
constexpr std::uint64_t splitMix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

} // namespace obskur
