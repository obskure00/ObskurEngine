#include "core/job_system.hpp"

#include <doctest/doctest.h>

#include <atomic>
#include <set>
#include <thread>
#include <vector>

using obskur::JobSystem;

TEST_CASE("JobSystem: every job runs once, on worker threads, and waitIdle waits for them") {
    JobSystem jobs(3);
    CHECK(jobs.threadCount() == 3);
    std::atomic<int> sum{0};
    std::mutex mutex;
    std::set<std::thread::id> threads;
    for (int i = 1; i <= 200; ++i) {
        jobs.submit([&, i] {
            sum += i;
            const std::lock_guard lock(mutex);
            threads.insert(std::this_thread::get_id());
        });
    }
    jobs.waitIdle();
    CHECK(sum == 200 * 201 / 2);
    CHECK(jobs.pending() == 0);
    CHECK(threads.count(std::this_thread::get_id()) == 0);
    CHECK(threads.size() >= 1);
    CHECK(threads.size() <= 3);
}

TEST_CASE("JobSystem: without workers jobs run inline; the destructor drains the queue") {
    JobSystem inline_(0);
    CHECK(inline_.threadCount() == 0);
    int ran = 0;
    inline_.submit([&] { ++ran; });
    CHECK(ran == 1); // already done when submit returns
    inline_.submit({}); // an empty job is ignored
    inline_.waitIdle();

    std::atomic<int> count{0};
    {
        JobSystem jobs(2);
        for (int i = 0; i < 64; ++i) jobs.submit([&] { ++count; });
    } // ~JobSystem finishes what was queued
    CHECK(count == 64);

    CHECK(JobSystem::defaultThreadCount() >= 1);
    CHECK(JobSystem::defaultThreadCount() <= 4);
}
