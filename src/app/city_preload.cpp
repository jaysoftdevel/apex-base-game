#include "city_preload.hpp"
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

CityPreload::CityPreload(gfx::Renderer& renderer,const OpenWorld& world,V3 origin)
    : worker_([this,&renderer,&world,origin](std::stop_token stop) {
        lowerPreloadPriority();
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

bool CityPreload::serviceUpload() {
    std::function<void()> upload;
    {
        const std::lock_guard lock(mutex_);
        upload=std::exchange(upload_,{});
    }
    if (!upload) return false;
    std::exception_ptr failure;
    try { upload(); }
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
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::microseconds(1250);
    while (std::chrono::steady_clock::now()<deadline && serviceUpload()) {}
}

std::unique_ptr<CityBuild> CityPreload::finish(const LoadingProgress& progress) {
    for (;;) {
        std::string phase;
        float completion{};
        {
            const std::lock_guard lock(mutex_);
            if (finished_) {
                if (error_) std::rethrow_exception(error_);
                return std::move(city_);
            }
            phase=phase_;
            completion=completion_;
        }
        if (progress) progress(phase,completion);
        if (!serviceUpload()) {
            std::unique_lock lock(mutex_);
            ready_.wait_for(lock,std::chrono::milliseconds(8),[&] { return finished_ || bool(upload_); });
        }
    }
}

} // namespace relay::app
