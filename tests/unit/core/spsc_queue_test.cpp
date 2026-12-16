// The lock-free single-producer single-consumer queue (roadmap M9.1, ARCHITECTURE.md §7.1).

#include "core/spsc_queue.hpp"

#include <doctest/doctest.h>

#include <thread>

using obskur::SpscQueue;

TEST_CASE("spsc queue: fills to capacity, pops in order and wraps around") {
    SpscQueue<int, 8> q;
    CHECK(q.capacity() == 7);
    CHECK(q.empty());
    CHECK_FALSE(q.pop().has_value());
    for (int i = 0; i < 7; ++i) CHECK(q.push(i));
    CHECK_FALSE(q.push(99)); // full
    CHECK(q.size() == 7);
    for (int i = 0; i < 7; ++i) {
        const auto v = q.pop();
        REQUIRE(v.has_value());
        CHECK(*v == i);
    }
    CHECK(q.empty());
    // Many rounds across the wrap point keep the order.
    int next = 0, expect = 0;
    for (int round = 0; round < 100; ++round) {
        for (int k = 0; k < 5; ++k) CHECK(q.push(next++));
        for (int k = 0; k < 5; ++k) CHECK(*q.pop() == expect++);
    }
    CHECK(q.empty());
}

TEST_CASE("spsc queue: one producer and one consumer thread pass every item in order") {
    SpscQueue<int, 64> q;
    constexpr int kCount = 200000;
    std::thread producer([&] {
        for (int i = 0; i < kCount;) {
            if (q.push(i)) ++i;
        }
    });
    int expect = 0;
    bool ordered = true;
    while (expect < kCount) {
        if (const auto v = q.pop()) {
            ordered = ordered && *v == expect;
            ++expect;
        }
    }
    producer.join();
    CHECK(ordered);
    CHECK(q.empty());
}
