#pragma once

#include <jsd/rigid_upload.hpp>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace relay::scene_detail {

// Only one borrowed renderer call can be outstanding, so a large model
// cannot build up an unbounded queue of decoded meshes. A superseded
// request unwinds on the worker, including disposal of partial handles.
template<class T>
class VehicleJob final : private jsd::RigidUpload {
    using Clock=std::chrono::steady_clock;
    struct Superseded {};
    std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Task> task_;
    std::exception_ptr commandError_,failure_;
    std::unique_ptr<T> value_;
    bool stopping_{},finished_{};
    std::thread worker_;

    void checkCancelled() override {
        const std::lock_guard lock(mutex_);
        if (stopping_) throw Superseded{};
    }

    void dispatch(Task work) override {
        std::unique_lock lock(mutex_);
        if (stopping_ && work.kind!=Kind::Release) throw Superseded{};
        commandError_={};
        task_=work;
        changed_.notify_one();
        changed_.wait(lock,[&]{return !task_;});
        if (commandError_) std::rethrow_exception(commandError_);
    }

public:
    template<class Build>
    explicit VehicleJob(Build build):worker_([this,build=std::move(build)]() mutable {
        Scope owner(*this);
        try { value_=build(); }
        catch (const Superseded&) {}
        catch (...) { failure_=std::current_exception(); }
        const std::lock_guard lock(mutex_);
        finished_=true;
        changed_.notify_one();
    }) {}

    void cancel() {
        const std::lock_guard lock(mutex_);
        stopping_=true;
    }

    // Admit commands up to a time budget. Do not wait for a decoder to
    // finish or for the mesh archive to free space on the frame thread.
    template<class Execute>
    bool service(Clock::time_point deadline,Execute execute,bool waitForFirst=false,bool liveTraffic=false) {
        bool serviced=false;
        for (;;) {
            std::unique_lock lock(mutex_);
            if (finished_) return true;
            if (Clock::now()>=deadline) return false;
            if (!task_) {
                if (!serviced && !waitForFirst) return false;
                const auto until=waitForFirst ? deadline :
                    std::min(deadline,Clock::now()+std::chrono::microseconds(80));
                if (liveTraffic) {
                    // A sub-millisecond condition-variable timeout can be rounded
                    // up to a scheduler tick. Give the worker a few chances to
                    // publish another small command without sleeping in a draw.
                    while (!finished_ && !task_) {
                        lock.unlock();
                        do {
                            std::this_thread::yield();
                            if (Clock::now()>=until) return false;
                        } while (!lock.try_lock());
                    }
                } else if (!changed_.wait_until(lock,until,[&]{return finished_ || task_;})) return false;
                if (finished_) return true;
                if (Clock::now()>=deadline) return false;
            }
            const auto work=*task_;
            const bool skip=stopping_ && work.kind!=Kind::Release;
            lock.unlock();
            std::exception_ptr error;
            try {
                if (skip) throw Superseded{};
                if (!execute(work)) return false;
            } catch (...) { error=std::current_exception(); }
            lock.lock();
            commandError_=error;
            task_.reset();
            changed_.notify_one();
            serviced=true;
        }
    }

    // Called only after service reports completion.
    std::unique_ptr<T> take() {
        worker_.join();
        if (failure_) std::rethrow_exception(failure_);
        return std::move(value_);
    }

    ~VehicleJob() {
        if (!worker_.joinable()) return;
        cancel();
        // Shutdown still owns a live renderer. Never join a worker waiting
        // for its resource destructors to run on this thread.
        while (!service(Clock::now()+std::chrono::milliseconds(8),
                        [](Task task){task();return true;},true)) {}
        worker_.join();
    }
};
}
