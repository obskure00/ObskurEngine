#pragma once

// A small worker pool (ARCHITECTURE.md §7.1 "Threads", roadmap M4.1). Asset loading hands it
// file reads, image decoding and JSON parsing; anything that touches GL or the registry stays on
// the main thread. Jobs run in submission order per worker, but several workers run at once, so
// jobs must not depend on each other's order.

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace obskur {

class JobSystem {
public:
    using Job = std::function<void()>;

    // threads = 0 runs every job inline inside submit(), on the calling thread: deterministic,
    // for tests and single-threaded platforms. A negative count picks one worker per hardware
    // thread minus one (for the main thread), between 1 and 4.
    explicit JobSystem(int threads = -1);
    // Finishes the jobs already queued, then joins the workers.
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    // Queues a job for a worker (or runs it now without workers). Thread-safe.
    void submit(Job job);
    // Blocks until every job submitted so far has finished.
    void waitIdle();

    int threadCount() const { return static_cast<int>(workers_.size()); }
    // Jobs queued or running.
    std::size_t pending() const;

    // The worker count a negative `threads` resolves to on this machine.
    static int defaultThreadCount();

private:
    void run();

#if defined(__cpp_lib_jthread)
    using Thread = std::jthread;
#else
    using Thread = std::thread; // standard libraries without jthread yet; joined in ~JobSystem
#endif

    mutable std::mutex mutex_;
    std::condition_variable wake_; // a job was queued, or the pool is stopping
    std::condition_variable idle_; // a job finished
    std::deque<Job> queue_;
    std::size_t running_ = 0;
    bool stopping_ = false;
    std::vector<Thread> workers_;
};

} // namespace obskur
