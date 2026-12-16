#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace uf::core::search {

/// Small persistent pool used by the index scanner. The calling thread always
/// participates, so a machine with one core still completes every range.
class ThreadPool {
public:
    explicit ThreadPool(unsigned worker_count = 0);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    /// Runs `fn(begin, end)` over [0, count) in chunks. Blocks until every
    /// range is complete. Safe to call repeatedly from one coordinator thread.
    void ParallelFor(std::size_t count, const std::function<void(std::size_t, std::size_t)>& fn);

    [[nodiscard]] unsigned size() const noexcept;

private:
    void WorkerLoop();

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable done_;
    const std::function<void(std::size_t, std::size_t)>* task_ = nullptr;
    std::size_t count_ = 0;
    std::size_t active_ = 0;
    std::size_t generation_ = 0;
    std::atomic<std::size_t> next_{ 0 };
    bool stopping_ = false;
};

} // namespace uf::core::search
