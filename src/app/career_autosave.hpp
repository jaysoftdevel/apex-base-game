#pragma once

#include "career.hpp"

#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace relay::app {

// Only the game thread submits snapshots. Never hold the queue lock during
// serialization, the legacy backup check or the atomic file replacement.
class CareerAutosave {
public:
    explicit CareerAutosave(std::function<void(const Career&)> write)
        : write_(std::move(write)),worker_([this] { run(); }) {}
    ~CareerAutosave() {
        {
            std::lock_guard lock(mutex_);
            stopping_=true;
        }
        changed_.notify_one();
        worker_.join();
    }

    void submit(const Career& career) {
        auto snapshot=std::make_unique<Career>(career);
        {
            std::lock_guard lock(mutex_);
            // A stalled disk needs only the latest unstarted snapshot.
            pending_.swap(snapshot);
        }
        changed_.notify_one();
    }
    void flush() {
        std::unique_lock lock(mutex_);
        changed_.wait(lock,[this] { return !writing_ && !pending_; });
    }
    std::exception_ptr takeError() {
        if (!failed_.load(std::memory_order_acquire)) return {};
        std::lock_guard lock(mutex_);
        failed_.store(false,std::memory_order_relaxed);
        return std::exchange(error_,{});
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool stopping_{},writing_{};
    std::unique_ptr<Career> pending_;
    std::atomic<bool> failed_{};
    std::exception_ptr error_;
    std::function<void(const Career&)> write_;
    std::thread worker_;

    void run() {
        for (;;) {
            std::unique_ptr<Career> snapshot;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock,[this] { return pending_ || stopping_; });
                if (!pending_) return;
                snapshot=std::move(pending_);
                writing_=true;
            }
            try {
                write_(*snapshot);
            } catch (...) {
                std::lock_guard lock(mutex_);
                error_=std::current_exception();
                failed_.store(true,std::memory_order_release);
            }
            {
                std::lock_guard lock(mutex_);
                writing_=false;
            }
            changed_.notify_all();
        }
    }
};

} // namespace relay::app
