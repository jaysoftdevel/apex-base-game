#pragma once

#include "world_art.hpp"

#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace relay::app {

class CityPreload {
public:
    CityPreload(gfx::Renderer&,const OpenWorld&,V3 origin,bool background=true);
    ~CityPreload();
    void serviceMenuFrame();
    std::unique_ptr<CityBuild> finish(const LoadingProgress& progress);

private:
    void dispatch(std::stop_token,std::function<void()>);
    bool serviceUpload(bool required);
    // Owned by the render thread. A successful reservation ends a pressure episode.
    std::chrono::steady_clock::time_point blockedSince_{};

    gfx::Renderer& renderer_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::function<void()> upload_;
    std::exception_ptr uploadError_,error_;
    std::unique_ptr<CityBuild> city_;
    std::string phase_="Preparing Glassport";
    float completion_{};
    bool waiting_{},finished_{};
    std::jthread worker_;
};

} // namespace relay::app
