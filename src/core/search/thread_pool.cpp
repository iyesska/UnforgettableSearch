#include "core/search/thread_pool.h"

#include <algorithm>

namespace uf::core::search {
namespace {

constexpr std::size_t kChunkSize = 4096;

unsigned default_worker_count() {
    const unsigned hardware = std::thread::hardware_concurrency();
    if (hardware <= 1) {
        return 0;
    }
    return std::min<unsigned>(hardware - 1, 15);
}

} // namespace

ThreadPool::ThreadPool(unsigned worker_count) {
    if (worker_count == 0) {
        worker_count = default_worker_count();
    }
    workers_.reserve(worker_count);
    for (unsigned index = 0; index < worker_count; ++index) {
        workers_.emplace_back([this] { WorkerLoop(); });
    }
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        ++generation_;
    }
    wake_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void ThreadPool::WorkerLoop() {
    std::size_t seen = 0;
    for (;;) {
        const std::function<void(std::size_t, std::size_t)>* task = nullptr;
        std::size_t count = 0;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this, &seen] { return stopping_ || generation_ != seen; });
            if (stopping_) {
                return;
            }
            seen = generation_;
            task = task_;
            count = count_;
        }
        if (task == nullptr) {
            continue;
        }
        for (;;) {
            const std::size_t begin = next_.fetch_add(kChunkSize, std::memory_order_relaxed);
            if (begin >= count) {
                break;
            }
            const std::size_t end = std::min(begin + kChunkSize, count);
            (*task)(begin, end);
        }
        {
            std::lock_guard lock(mutex_);
            if (active_ > 0) {
                --active_;
            }
            if (active_ == 0) {
                done_.notify_all();
            }
        }
    }
}

void ThreadPool::ParallelFor(
    std::size_t count, const std::function<void(std::size_t, std::size_t)>& fn) {
    if (count == 0) {
        return;
    }
    {
        std::lock_guard lock(mutex_);
        task_ = &fn;
        count_ = count;
        next_.store(0, std::memory_order_relaxed);
        active_ = workers_.size();
        ++generation_;
    }
    wake_.notify_all();

    for (;;) {
        const std::size_t begin = next_.fetch_add(kChunkSize, std::memory_order_relaxed);
        if (begin >= count) {
            break;
        }
        const std::size_t end = std::min(begin + kChunkSize, count);
        fn(begin, end);
    }

    std::unique_lock lock(mutex_);
    done_.wait(lock, [this] { return active_ == 0; });
    task_ = nullptr;
    count_ = 0;
}

unsigned ThreadPool::size() const noexcept {
    return static_cast<unsigned>(workers_.size() + 1);
}

} // namespace uf::core::search
