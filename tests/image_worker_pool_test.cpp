#include "image_worker_pool.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

int main() {
    std::mutex mutex;
    std::condition_variable cv;
    bool release = false;
    std::atomic<int> active{0}, peak{0}, affinityCalls{0}, completed{0};
    BoundedWorkerPool pool(1, 2, [&]() { ++affinityCalls; return true; });
    auto job = [&]() {
        int now = ++active;
        int seen = peak.load();
        while(now > seen && !peak.compare_exchange_weak(seen, now)) {}
        {
            std::unique_lock<std::mutex> lock(mutex);
            cv.wait(lock, [&]() { return release; });
        }
        ++completed;
        --active;
    };
    if(pool.workerCount() != 1 || !pool.affinityReady() || affinityCalls != 1) return 1;
    if(!pool.submit(job)) return 2;
    for(int i = 0; i < 100 && active.load() == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if(active.load() != 1) return 3;
    if(!pool.submit(job) || !pool.submit(job)) return 4;
    if(pool.queued() > 2 || pool.submit(job)) return 5;
    {
        std::lock_guard<std::mutex> lock(mutex);
        release = true;
    }
    cv.notify_all();
    pool.stop();
    if(peak.load() != 1 || completed.load() != 3) return 6;
    std::atomic<int> rejectedAffinityCalls{0};
    BoundedWorkerPool rejected(2, 2, [&]() { ++rejectedAffinityCalls; return false; });
    if(rejectedAffinityCalls != 2 || rejected.affinityReady() || rejected.submit([]() {})) return 7;

    // Synthetic decode job hands an image result to the render-thread queue.
    struct Result { int generation; std::string pixels; };
    std::mutex resultMutex;
    std::queue<Result> results;
    const std::thread::id renderThread = std::this_thread::get_id();
    std::atomic<bool> workerThreadDiffers{false};
    BoundedWorkerPool imagePool(1, 2);
    if(!imagePool.submit([&]() {
        workerThreadDiffers.store(std::this_thread::get_id() != renderThread);
        std::lock_guard<std::mutex> lock(resultMutex);
        results.push(Result{7, "synthetic-image"});
    })) return 8;
    imagePool.stop();
    if(!workerThreadDiffers.load()) return 9;
    const int activeGeneration = 8;
    int rendered = 0;
    {
        std::lock_guard<std::mutex> lock(resultMutex);
        if(results.empty()) return 10;
        Result result = results.front();
        results.pop();
        if(result.generation == activeGeneration) ++rendered;
    }
    if(rendered != 0) return 11;

    std::cout << "image worker pool checks passed: bounded queue, affinity, handoff, stale discard\n";
    return 0;
}
