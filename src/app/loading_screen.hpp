#pragma once

#include "screenshot.hpp"
#include "loading_cinema.hpp"
#include <optional>
#include <jsd/game_shell.hpp>
#include <chrono>
#include <string>

namespace relay { class Scene; class Interface; }
namespace relay::app {

// The menu can open once the interface is ready. A live benchmark still
// has to build the city, bind the start district and prepare its fleet.
struct BenchmarkLoading {
    static constexpr float engineReady=.30f;
    static constexpr float startup(float amount) { return engineReady*(amount/.94f); }
    static constexpr float preparation(float amount) { return engineReady+(.99f-engineReady)*amount; }
};

class LoadingScreen {
public:
    explicit LoadingScreen(rf::Platform&,const std::filesystem::path& profile={});
    void begin(std::string_view phase,bool animate=false);
    void select(Scene&,Interface&,rf::gfx::Renderer&,LoadingCar);
    void beginCancelable(std::string_view phase);
    void update(std::string_view phase,float completion,bool force=false);
    ScreenshotWriter& screenshots() { return screenshots_; }
    bool skipRequested() const { return skipRequested_; }

private:
    void start(std::string_view phase,bool animate,bool cancelable);
    rf::Platform& platform_;
    jsd::shell::Window shell_;
    ScreenshotWriter screenshots_;
    std::chrono::steady_clock::time_point lastDraw_{};
    Scene* scene_{};
    Interface* ui_{};
    rf::gfx::Renderer* renderer_{};
    std::optional<LoadingCar> car_;
    LoadingClock clock_;
    std::string lastPhase_;
    float completion_=0.f,displayed_=0.f,lastOpening_=-1.f;
    int lastPercent_=-1;
    int lastWidth_=0,lastHeight_=0;
    bool cancelable_{},skipRequested_{};
};

} // namespace relay::app
