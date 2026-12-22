#include "core/job_system.hpp"
#include "core/profile.hpp"

#include <algorithm>
#include <utility>

namespace obskur {

int JobSystem::defaultThreadCount() {
    const int hardware = static_cast<int>(std::thread::hardware_concurrency());
    return std::clamp(hardware - 1, 1, 4);
}

JobSystem::JobSystem(int threads) {
    const int count = threads < 0 ? defaultThreadCount() : threads;
    workers_.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) workers_.emplace_back([this] { run(); });
}

JobSystem::~JobSystem() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    for (Thread& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
}

void JobSystem::submit(Job job) {
    if (!job) return;
    if (workers_.empty()) {
        job();
        return;
    }
    {
        const std::lock_guard lock(mutex_);
        queue_.push_back(std::move(job));
    }
    wake_.notify_one();
}

void JobSystem::waitIdle() {
    OBSKUR_ZONE("Wait for jobs");
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return queue_.empty() && running_ == 0; });
}

std::size_t JobSystem::pending() const {
    const std::lock_guard lock(mutex_);
    return queue_.size() + running_;
}

void JobSystem::run() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
        // Queued jobs still run when the pool stops, so nothing submitted is lost.
        if (queue_.empty()) return;
        Job job = std::move(queue_.front());
        queue_.pop_front();
        ++running_;
        lock.unlock();
        job();
        job = nullptr; // release captures outside the lock
        lock.lock();
        --running_;
        if (queue_.empty() && running_ == 0) idle_.notify_all();
    }
}

} // namespace obskur
