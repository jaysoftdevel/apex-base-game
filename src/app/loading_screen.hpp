#pragma once

#include "screenshot.hpp"
#include <jsd/game_shell.hpp>
#include <jsd/assets.hpp>
#include <chrono>
#include <string>

namespace relay::app {

class LoadingScreen {
public:
    explicit LoadingScreen(rf::Platform&,const std::filesystem::path& profile={});
    void begin(std::string_view phase,bool animate=false);
    void beginCancelable(std::string_view phase);
    void loadBackdrop(const std::filesystem::path& assetRoot,jsd::Image artwork={});
    void update(std::string_view phase,float completion,bool force=false);
    ScreenshotWriter& screenshots() { return screenshots_; }
    bool skipRequested() const { return skipRequested_; }

private:
    void start(std::string_view phase,bool animate,bool cancelable);
    rf::Platform& platform_;
    jsd::shell::Window shell_;
    ScreenshotWriter screenshots_;
    std::chrono::steady_clock::time_point lastDraw_{},openingStart_{};
    jsd::Image backdrop_;
    std::string lastPhase_;
    float completion_=0.f,lastOpening_=-1.f;
    int lastPercent_=-1;
    int lastWidth_=0,lastHeight_=0;
    bool cancelable_{},skipRequested_{};
};

} // namespace relay::app
