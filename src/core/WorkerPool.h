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
        std::array<std::future<void>, maxWorkers> jobs;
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
    WorkerPool() {
        const unsigned cores = std::thread::hardware_concurrency();
        const unsigned limit = (std::min)(maxWorkers, cores > 1 ? cores - 1 : 0u);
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
    std::array<std::thread, maxWorkers> threads;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::packaged_task<void()>> queue;
    unsigned count = 0;
    bool stopping = false;
};
} // namespace ro
