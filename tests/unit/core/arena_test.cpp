#include "core/arena.hpp"
#include "core/pool.hpp"
#include "support/alloc_counter.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

using obskur::FrameArena;
using obskur::ObjectPool;

TEST_CASE("FrameArena aligns and separates allocations") {
    FrameArena arena(256);
    auto* a = static_cast<char*>(arena.allocate(3, 1));
    auto* b = static_cast<std::uint64_t*>(arena.allocate(sizeof(std::uint64_t), 8));
    auto* c = static_cast<char*>(arena.allocate(1, 64));
    CHECK(reinterpret_cast<std::uintptr_t>(b) % 8 == 0);
    CHECK(reinterpret_cast<std::uintptr_t>(c) % 64 == 0);
    CHECK(reinterpret_cast<char*>(b) >= a + 3);
    CHECK(c >= reinterpret_cast<char*>(b + 1));
    CHECK(arena.used() >= 3 + 8 + 1);

    struct Point {
        int x, y;
    };
    Point* p = arena.create<Point>(Point{4, 5});
    CHECK(p->x == 4);
    CHECK(p->y == 5);
    auto values = arena.allocateArray<int>(10);
    CHECK(values.size() == 10u);
    for (const int v : values) CHECK(v == 0);
}

TEST_CASE("FrameArena grows into new blocks and merges them on reset") {
    FrameArena arena(128);
    CHECK(arena.blockCount() == 1u);
    std::set<void*> pointers;
    for (int i = 0; i < 40; ++i) pointers.insert(arena.allocate(32, 16));
    CHECK(pointers.size() == 40u); // all distinct
    CHECK(arena.blockCount() > 1u);
    const std::size_t used = arena.used();
    CHECK(used >= 40u * 32u);

    arena.reset();
    CHECK(arena.used() == 0u);
    CHECK(arena.blockCount() == 1u);
    CHECK(arena.capacity() >= used);
    CHECK(arena.highWater() == used);

    // The same frame again fits in the merged block: no more heap blocks.
    const std::uint64_t blocks = arena.heapAllocations();
    for (int i = 0; i < 40; ++i) arena.allocate(32, 16);
    CHECK(arena.heapAllocations() == blocks);
    CHECK(arena.blockCount() == 1u);

    // A request larger than any block gets a block of its own.
    void* big = arena.allocate(100000, 8);
    CHECK(big != nullptr);
    CHECK(arena.capacity() >= 100000u);
}

TEST_CASE("FrameArena frames allocate nothing from the heap after warm-up") {
    FrameArena arena(1024);
    auto frame = [&arena](int n) {
        for (int i = 0; i < n; ++i) {
            auto span = arena.allocateArray<float>(static_cast<std::size_t>(i % 7 + 1));
            span[0] = static_cast<float>(i);
        }
        arena.reset();
    };
    frame(500); // warm-up: the largest frame
    obskur::test::AllocationScope scope;
    for (int f = 0; f < 10; ++f) frame(500 - f * 30);
    CHECK(scope.count() == 0u);
}

TEST_CASE("ObjectPool reuses slots and keeps addresses stable") {
    ObjectPool<std::string, 4> pool;
    std::vector<std::string*> objects;
    for (int i = 0; i < 10; ++i) objects.push_back(pool.create(std::to_string(i)));
    CHECK(pool.size() == 10u);
    CHECK(pool.capacity() == 12u);
    CHECK(pool.chunkCount() == 3u);
    for (int i = 0; i < 10; ++i) CHECK(*objects[static_cast<std::size_t>(i)] == std::to_string(i));

    std::string* third = objects[3];
    pool.destroy(third);
    CHECK(pool.size() == 9u);
    std::string* again = pool.create("again");
    CHECK(again == third); // last freed, first reused
    CHECK(*objects[2] == "2");
    pool.destroy(nullptr);

    int visited = 0;
    pool.forEach([&visited](std::string&) { ++visited; });
    CHECK(visited == 10);

    pool.clear();
    CHECK(pool.size() == 0u);
    CHECK(pool.capacity() == 12u);
}

TEST_CASE("ObjectPool allocates nothing after warm-up and destroys live objects") {
    struct Counted {
        int* live;
        explicit Counted(int* l) : live(l) { ++*live; }
        ~Counted() { --*live; }
        Counted(const Counted&) = delete;
        Counted& operator=(const Counted&) = delete;
    };
    int live = 0;
    {
        ObjectPool<Counted, 16> pool;
        pool.reserve(40);
        CHECK(pool.capacity() >= 40u);
        obskur::test::AllocationScope scope;
        std::vector<Counted*> objects;
        objects.reserve(40);
        const std::uint64_t afterReserve = scope.count();
        for (int round = 0; round < 5; ++round) {
            for (int i = 0; i < 40; ++i) objects.push_back(pool.create(&live));
            CHECK(live == 40);
            for (Counted* c : objects) pool.destroy(c);
            objects.clear();
            CHECK(live == 0);
        }
        CHECK(scope.count() == afterReserve);
        for (int i = 0; i < 7; ++i) pool.create(&live);
        CHECK(live == 7);
    }
    CHECK(live == 0); // the pool's destructor destroyed the live objects
}
