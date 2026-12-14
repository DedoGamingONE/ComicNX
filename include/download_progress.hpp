#pragma once

#include <atomic>
#include <cstddef>
#include <string>

namespace dlmgr {

// UI-agnostic snapshot. queuePosition is one-based among active galleries.
struct ProgressEvent {
    std::string site;
    std::string id;
    std::string title;
    int imagesDone = 0;
    int imagesTotal = 0;
    int queuePosition = 0;
};

// Single-producer/single-consumer bounded mailbox. publish never waits: a
// full mailbox drops the newest update, preserving input and worker progress.
class ProgressMailbox {
public:
    static const std::size_t Capacity = 16;

    ProgressMailbox() : head_(0), tail_(0) {}
    bool publish(const ProgressEvent &event) {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next = (head + 1) % Capacity;
        if(next == tail_.load(std::memory_order_acquire)) return false;
        events_[head] = event;
        head_.store(next, std::memory_order_release);
        return true;
    }
    bool poll(ProgressEvent &event) {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if(tail == head_.load(std::memory_order_acquire)) return false;
        event = events_[tail];
        tail_.store((tail + 1) % Capacity, std::memory_order_release);
        return true;
    }
private:
    ProgressEvent events_[Capacity];
    std::atomic<std::size_t> head_;
    std::atomic<std::size_t> tail_;
};

} // namespace dlmgr
