#pragma once

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <utility>

namespace ro {

// Only submit CPU work on owned buffers. Never pump the game or Qt event loop
// while waiting. A worker submitting nested work runs it inline to avoid starvation.
class WorkerPool {
public:
    static constexpr unsigned maxWorkers = 3;

    static WorkerPool& instance() {
        static WorkerPool pool;
        return pool;
    }

    // A separate queue keeps large batches from delaying archive reads
    // and ordinary gameplay work. Threads sleep between map builds.
    static WorkerPool& mapFilters() {
        const unsigned cores = std::thread::hardware_concurrency();
        if (cores < 8) return instance();
        static WorkerPool pool((std::min)(cores - 4, mapWorkerLimit));
        return pool;
    }
    unsigned concurrency() const { return count; }

    // Avoid waiting behind long xBRZ jobs for the next texture's bytes.
    // On small CPUs share the existing workers instead of oversubscribing.
    static WorkerPool& archiveReads() {
        if (std::thread::hardware_concurrency() < 4) return instance();
        static WorkerPool pool(2);
        return pool;
    }

    // Keep blocking loose-file I/O out of the CPU queue used by rows()
    // and archive decompression. Created lazily on the first cold read.
    static WorkerPool& fileReads() {
        // Two pairs can start together without the fourth file waiting
        // behind three open/read calls on larger hosts.
        static WorkerPool pool(std::thread::hardware_concurrency() >= 8 ? 4u : maxWorkers);
        return pool;
    }

    // Optional work must never fall back to running on the render thread.
    template<class F>
    auto trySubmit(F work, size_t maxQueued = 0) {
        using Future = std::future<decltype(work())>;
        if (insideWorker || !count) return Future{};
        std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
        if (!lock || stopping || queue.size() > maxQueued || queue.size() >= 32) return Future{};
        std::packaged_task<decltype(work())()> task(std::move(work));
        auto result = task.get_future();
        queue.emplace_back([job = std::move(task)]() mutable { job(); });
        lock.unlock();
        ready.notify_one();
        return result;
    }

    template<class F>
    auto submit(F work) {
        std::packaged_task<decltype(work())()> task(std::move(work));
        auto result = task.get_future();
        if (!insideWorker && count) {
            std::unique_lock<std::mutex> lock(mutex);
            if (!stopping && queue.size() < 32) {
                queue.emplace_back([job = std::move(task)]() mutable { job(); });
                lock.unlock();
                ready.notify_one();
                return result;
            }
        }
        task();
        return result;
    }

    // Half-open, non-overlapping ranges. Join even on failure so captured
    // references cannot outlive the caller. The caller processes one slice.
    template<class F>
    void rows(int height, int minRows, F work) {
        const int parts = (std::min)(int(count) + 1, height / minRows);
        if (insideWorker || parts < 2) {
            work(0, height);
            return;
        }
        std::array<std::future<void>, mapWorkerLimit> jobs;
        try {
            for (int i = 1; i < parts; ++i) {
                jobs[i-1] = submit([&, i] { work(height*i/parts, height*(i+1)/parts); });
            }
            work(0, height / parts);
            for (auto& job : jobs) if (job.valid()) job.get();
        } catch (...) {
            for (auto& job : jobs) if (job.valid()) job.wait();
            throw;
        }
    }

private:
    static constexpr unsigned mapWorkerLimit = 6;
    explicit WorkerPool(unsigned budget = maxWorkers) {
        const unsigned cores = std::thread::hardware_concurrency();
        const unsigned limit = (std::min)(budget, cores > 1 ? cores - 1 : 0u);
        try {
            for (; count < limit; ++count) threads[count] = std::thread([this] {
                insideWorker = true;
                for (;;) {
                    std::packaged_task<void()> job;
                    {
                        std::unique_lock<std::mutex> lock(mutex);
                        ready.wait(lock, [this] { return stopping || !queue.empty(); });
                        if (queue.empty()) return;
                        job = std::move(queue.front());
                        queue.pop_front();
                    }
                    job();
                }
            });
        } catch (const std::system_error&) {
            // Keep any successfully started threads. Zero workers is supported.
        }
    }
    ~WorkerPool() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
        }
        ready.notify_all();
        for (auto& thread : threads) if (thread.joinable()) thread.join();
    }

    inline static thread_local bool insideWorker = false;
    std::array<std::thread, mapWorkerLimit> threads;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::packaged_task<void()>> queue;
    unsigned count = 0;
    bool stopping = false;
};
} // namespace ro
