#include "core/rng.hpp"

#include <utility>

namespace obskur {

namespace {

constexpr std::uint64_t kMultiplier = 6364136223846793005ULL;

} // namespace

Rng::Rng(std::uint64_t seed, std::uint64_t stream) {
    state_ = 0;
    inc_ = (stream << 1u) | 1u;
    nextU32();
    state_ += seed;
    nextU32();
}

Rng Rng::fromState(std::uint64_t state, std::uint64_t increment) {
    return Rng(Raw{}, state, increment);
}

std::uint32_t Rng::nextU32() {
    const std::uint64_t old = state_;
    state_ = old * kMultiplier + inc_;
    const auto xorshifted = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
    const auto rot = static_cast<std::uint32_t>(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((~rot + 1u) & 31u));
}

std::uint64_t Rng::nextU64() {
    const std::uint64_t hi = nextU32();
    return (hi << 32u) | nextU32();
}

std::uint32_t Rng::below(std::uint32_t bound) {
    if (bound == 0) return 0;
    // 2^32 mod bound: outputs below it would make the low residues more likely.
    const std::uint32_t threshold = (~bound + 1u) % bound;
    for (;;) {
        const std::uint32_t r = nextU32();
        if (r >= threshold) return r % bound;
    }
}

std::int32_t Rng::range(std::int32_t lo, std::int32_t hi) {
    if (lo > hi) std::swap(lo, hi);
    const auto span = static_cast<std::uint64_t>(static_cast<std::int64_t>(hi) - lo) + 1u;
    if (span > 0xffffffffULL) return static_cast<std::int32_t>(nextU32()); // the full int32 range
    const std::uint32_t offset = below(static_cast<std::uint32_t>(span));
    return static_cast<std::int32_t>(static_cast<std::int64_t>(lo) + offset);
}

float Rng::nextFloat() {
    return static_cast<float>(nextU32() >> 8u) * (1.0f / 16777216.0f);
}

double Rng::nextDouble() {
    return static_cast<double>(nextU64() >> 11u) * (1.0 / 9007199254740992.0);
}

float Rng::uniform(float lo, float hi) {
    return lo + (hi - lo) * nextFloat();
}

bool Rng::chance(float p) {
    return nextFloat() < p;
}

Rng Rng::fork(std::uint64_t salt) {
    const std::uint64_t seed = splitMix64(nextU64() ^ splitMix64(salt));
    return Rng(seed, splitMix64(seed ^ inc_));
}

void Rng::advance(std::uint64_t delta) {
    // Brown, "Random number generation with arbitrary strides" (1994), as in pcg32_advance_r.
    std::uint64_t accMult = 1u;
    std::uint64_t accPlus = 0u;
    std::uint64_t curMult = kMultiplier;
    std::uint64_t curPlus = inc_;
    while (delta > 0) {
        if (delta & 1u) {
            accMult *= curMult;
            accPlus = accPlus * curMult + curPlus;
        }
        curPlus = (curMult + 1u) * curPlus;
        curMult *= curMult;
        delta >>= 1u;
    }
    state_ = accMult * state_ + accPlus;
}

} // namespace obskur
