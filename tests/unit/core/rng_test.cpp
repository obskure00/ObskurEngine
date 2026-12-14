#include "core/rng.hpp"

#include <doctest/doctest.h>

#include <array>
#include <climits>
#include <cstdint>
#include <cstring>
#include <set>

using obskur::Rng;

TEST_CASE("Rng reproduces the PCG32 reference outputs") {
    // pcg32-demo from pcg-c-basic: pcg32_srandom_r(&rng, 42u, 54u).
    Rng rng(42u, 54u);
    const std::array<std::uint32_t, 6> expected{0xa15c02b7u, 0x7b47f409u, 0xba1d3330u,
                                                0x83d2f293u, 0xbfa4784bu, 0xcbed606eu};
    for (const std::uint32_t value : expected) CHECK(rng.nextU32() == value);
}

TEST_CASE("Rng derived values are fixed on every platform") {
    // Fixed outputs: these must match on Windows, macOS and Linux (§3 invariant 5).
    Rng rng(2026u, 12u);
    std::uint64_t hash = 0xcbf29ce484222325ULL; // FNV-1a over every derived value
    const auto mix = [&hash](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            hash ^= (v >> (8 * i)) & 0xffu;
            hash *= 0x100000001b3ULL;
        }
    };
    for (int i = 0; i < 1000; ++i) {
        mix(rng.below(1000u));
        mix(static_cast<std::uint32_t>(rng.range(-50, 50)));
        float f = rng.nextFloat();
        std::uint32_t fb = 0;
        static_assert(sizeof f == sizeof fb);
        std::memcpy(&fb, &f, sizeof f);
        mix(fb);
        double d = rng.nextDouble();
        std::uint64_t db = 0;
        std::memcpy(&db, &d, sizeof d);
        mix(db);
        mix(rng.chance(0.25f) ? 1u : 0u);
    }
    CHECK(hash == 17004019254424224385ULL);
}

TEST_CASE("Rng seeds and streams give different sequences") {
    Rng a(1u, 1u);
    Rng b(1u, 1u);
    Rng c(2u, 1u);
    Rng d(1u, 2u);
    bool cDiffers = false;
    bool dDiffers = false;
    for (int i = 0; i < 16; ++i) {
        const std::uint32_t va = a.nextU32();
        CHECK(va == b.nextU32());
        cDiffers |= va != c.nextU32();
        dDiffers |= va != d.nextU32();
    }
    CHECK(cDiffers);
    CHECK(dDiffers);
}

TEST_CASE("Rng ranges stay in bounds and reach both ends") {
    Rng rng(7u);
    std::set<int> seen;
    for (int i = 0; i < 2000; ++i) {
        const int v = rng.range(-3, 3);
        CHECK(v >= -3);
        CHECK(v <= 3);
        seen.insert(v);
        CHECK(rng.below(10u) < 10u);
        const float f = rng.nextFloat();
        CHECK(f >= 0.0f);
        CHECK(f < 1.0f);
        const double g = rng.nextDouble();
        CHECK(g >= 0.0);
        CHECK(g < 1.0);
        const float u = rng.uniform(-2.0f, 5.0f);
        CHECK(u >= -2.0f);
        CHECK(u <= 5.0f);
    }
    CHECK(seen.size() == 7u);
    CHECK(rng.below(0u) == 0u);
    CHECK(rng.range(4, 4) == 4);
    CHECK(rng.range(9, 2) >= 2); // swapped bounds
    CHECK_FALSE(rng.chance(0.0f));
    CHECK(rng.chance(1.0f));
    const int full = rng.range(INT32_MIN, INT32_MAX); // the whole int32 range is allowed
    (void)full;
}

TEST_CASE("Rng below is unbiased") {
    // 3 buckets over 30000 draws: each count stays near 10000 (6 sigma ≈ 490).
    Rng rng(99u);
    std::array<int, 3> counts{};
    for (int i = 0; i < 30000; ++i) ++counts[rng.below(3u)];
    for (const int c : counts) {
        CHECK(c > 9500);
        CHECK(c < 10500);
    }
}

TEST_CASE("Rng advance, fork and raw state") {
    Rng a(5u, 9u);
    Rng b = a;
    for (int i = 0; i < 1000; ++i) a.nextU32();
    b.advance(1000u);
    CHECK(a == b);
    CHECK(a.nextU32() == b.nextU32());

    Rng restored = Rng::fromState(a.state(), a.increment());
    CHECK(restored == a);
    CHECK(restored.nextU32() == a.nextU32());

    // Forks are reproducible and independent of the parent's later use.
    Rng p1(11u);
    Rng p2(11u);
    Rng f1 = p1.fork(3u);
    Rng f2 = p2.fork(3u);
    CHECK(f1 == f2);
    CHECK(f1.nextU32() == f2.nextU32());
    Rng p3(11u);
    Rng g = p3.fork(4u);
    CHECK_FALSE(g == f2);
    CHECK(obskur::splitMix64(0u) == 0xe220a8397b1dcdafULL);
}
