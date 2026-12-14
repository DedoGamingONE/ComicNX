#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Fixed-size worker pool with a strict queued-job cap. Initialization executes
// on each worker before any job; callers can use it to establish affinity.
class BoundedWorkerPool {
public:
    using Job = std::function<void()>;
    using WorkerInit = std::function<bool()>;

    BoundedWorkerPool(std::size_t workers, std::size_t maxQueued, WorkerInit init = WorkerInit())
        : maxQueued_(maxQueued), init_(init) {
        if(workers == 0 || maxQueued == 0) return;
        for(std::size_t i = 0; i < workers; ++i)
            threads_.emplace_back([this]() { run(); });
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this]() { return initializedWorkers_ == threads_.size(); });
        ready_ = !initializationFailed_;
        if(initializationFailed_) stopping_ = true;
        lock.unlock();
        cv_.notify_all();
    }
    ~BoundedWorkerPool() { stop(); }
    BoundedWorkerPool(const BoundedWorkerPool&) = delete;
    BoundedWorkerPool& operator=(const BoundedWorkerPool&) = delete;

    bool submit(Job job) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(stopping_ || !ready_ || jobs_.size() >= maxQueued_) return false;
        jobs_.push_back(std::move(job));
        cv_.notify_one();
        return true;
    }
    std::size_t queued() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return jobs_.size();
    }
    std::size_t workerCount() const { return threads_.size(); }
    bool affinityReady() const { return ready_; }
    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        cv_.notify_all();
        for(auto &thread : threads_) if(thread.joinable()) thread.join();
        threads_.clear();
    }

private:
    void run() {
        const bool initialized = !init_ || init_();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if(!initialized) {
                initializationFailed_ = true;
                stopping_ = true;
            }
            ++initializedWorkers_;
        }
        cv_.notify_all();
        for(;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
                if(stopping_ && jobs_.empty()) return;
                if(jobs_.empty()) continue;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            job();
        }
    }
    const std::size_t maxQueued_;
    WorkerInit init_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::vector<std::thread> threads_;
    bool stopping_ = false;
    bool ready_ = false;
    bool initializationFailed_ = false;
    std::size_t initializedWorkers_ = 0;
};
