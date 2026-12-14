#pragma once

#include <cstdint>

namespace obskur::test {

// Heap allocations made through the global operator new since the program started. obskur_tests
// replaces operator new (alloc_counter.cpp) to count them, so tests can show that hot paths
// allocate nothing (ARCHITECTURE.md §3 invariant 6).
std::uint64_t heapAllocations();

// Counts the allocations made while it is alive.
class AllocationScope {
public:
    AllocationScope() : start_(heapAllocations()) {}
    std::uint64_t count() const { return heapAllocations() - start_; }

private:
    std::uint64_t start_;
};

} // namespace obskur::test
