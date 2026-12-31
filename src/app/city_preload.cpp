#include "city_preload.hpp"
#include <algorithm>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

namespace relay::app {
namespace {
struct PreloadCancelled {};

void lowerPreloadPriority() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS,0,9);
#endif
}
}

CityPreload::CityPreload(gfx::Renderer& renderer,const OpenWorld& world,V3 origin,bool background)
    : renderer_(renderer),worker_([this,&renderer,&world,origin,background](std::stop_token stop) {
        if (background) lowerPreloadPriority();
        std::unique_ptr<CityBuild> city;
        std::exception_ptr failure;
        try {
            city=std::make_unique<CityBuild>(renderer,world,origin,
                [&](std::string_view phase,float completion) {
                    if (stop.stop_requested()) throw PreloadCancelled{};
                    const std::lock_guard lock(mutex_);
                    if (phase!=phase_) phase_=phase;
                    completion_=completion;
                },
                [&](std::function<void()> upload) { dispatch(stop,std::move(upload)); });
        } catch (...) {
            failure=std::current_exception();
        }
        {
            const std::lock_guard lock(mutex_);
            city_=std::move(city);
            error_=failure;
            finished_=true;
        }
        ready_.notify_all();
    }) {}

CityPreload::~CityPreload() {
    // Take the mutex when requesting stop so a pending wait cannot miss the notification.
    {
        const std::lock_guard lock(mutex_);
        worker_.request_stop();
    }
    ready_.notify_all();
    worker_.join();
}

void CityPreload::dispatch(std::stop_token stop,std::function<void()> upload) {
    std::unique_lock lock(mutex_);
    if (stop.stop_requested()) throw PreloadCancelled{};
    upload_=std::move(upload);
    uploadError_={};
    waiting_=true;
    ready_.notify_all();
    ready_.wait(lock,[&] { return !waiting_ || stop.stop_requested(); });
    if (stop.stop_requested()) throw PreloadCancelled{};
    if (uploadError_) std::rethrow_exception(uploadError_);
}

bool CityPreload::serviceUpload(bool required) {
    std::function<void()> upload;
    {
        const std::lock_guard lock(mutex_);
        upload=std::exchange(upload_,{});
    }
    if (!upload) return false;
    std::exception_ptr failure;
    try {
        // The menu must never do synchronous archive I/O. During an explicit
        // load, allow transient pressure to clear, then use normal foreground
        // staging. A full archive must not hold up even resident uploads.
        auto staging=renderer_.tryBackgroundMeshStaging();
        if (staging) blockedSince_={};
        else {
            using Clock=std::chrono::steady_clock;
            const auto now=Clock::now();
            if (required && blockedSince_==Clock::time_point{}) blockedSince_=now;
            if (!required || now-blockedSince_<std::chrono::milliseconds(8)) {
                const std::lock_guard lock(mutex_);
                upload_=std::move(upload);
                return false;
            }
        }
        upload();
    }
    catch (...) { failure=std::current_exception(); }
    {
        const std::lock_guard lock(mutex_);
        uploadError_=failure;
        waiting_=false;
    }
    ready_.notify_all();
    return true;
}

void CityPreload::serviceMenuFrame() {
    using Clock=std::chrono::steady_clock;
    const auto deadline=Clock::now()+std::chrono::microseconds(1250);
    while (serviceUpload(false)) {
        const auto now=Clock::now();
        if (now>=deadline) break;
        // The worker needs a scheduling turn to enqueue the next upload. A
        // brief wait lets bursts complete without pairing every upload with a frame.
        std::unique_lock lock(mutex_);
        const auto next=std::min(deadline,now+std::chrono::microseconds(160));
        if (!ready_.wait_until(lock,next,[&] { return finished_ || bool(upload_); }) || finished_) break;
    }
}

std::unique_ptr<CityBuild> CityPreload::finish(const LoadingProgress& progress) {
    using Clock=std::chrono::steady_clock;
    auto nextProgress=Clock::time_point::min();
    for (;;) {
        std::string phase;
        float completion{};
        bool pending{};
        const auto now=Clock::now();
        const bool report=progress && now>=nextProgress;
        {
            const std::lock_guard lock(mutex_);
            if (finished_) {
                if (error_) std::rethrow_exception(error_);
                return std::move(city_);
            }
            pending=bool(upload_);
            if (report) {
                phase=phase_;
                completion=completion_;
            }
        }
        // Give a waiting worker its turn before an expensive presentation
        // or an optional fleet upload. Poll cancellation first on entry.
        const bool beforeFrame=pending && report && nextProgress!=Clock::time_point::min();
        bool submitted=beforeFrame && serviceUpload(true);
        if (report) {
            progress(phase,completion);
            // Poll the presentation clock frequently, but allow a burst
            // of pending transfers even if Present consumed a whole refresh.
            nextProgress=Clock::now()+std::chrono::milliseconds(1);
        }
        if (!beforeFrame && pending) submitted=serviceUpload(true);
        if (submitted) continue;
        std::unique_lock lock(mutex_);
        if (pending) {
            // Only sleep on an actual staging refusal. A new command that
            // arrived during presentation should run immediately.
            ready_.wait_for(lock,std::chrono::microseconds(400));
        } else {
            ready_.wait_until(lock,progress?nextProgress:Clock::now()+std::chrono::milliseconds(8),
                              [&]{return finished_ || bool(upload_);});
        }
    }
}

} // namespace relay::app
