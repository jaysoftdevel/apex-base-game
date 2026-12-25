#pragma once

#include "hud.hpp"
#include "drive_inspection.hpp"
#include "sdl_game.hpp"
#include <chrono>

namespace relay::app {

struct Input {
    UiInput ui;
    OrbitInput orbit;
    float gas{}, brake{}, steer{}, hand{}, overdrive{};
    int shift{};
    bool quit{}, recover{}, service{}, camera{}, transmission{}, fps{}, map{}, lights{}, lostFocus{}, displayChanged{};
    bool digitalSteering{}, frontView{}, screenshot{}, horn{};
    bool radioToggle{}, radioNext{}, radioStation{}, radioMute{};
};
class Controls {
public:
    explicit Controls(rf::Platform& platform);
    ~Controls();
    Input poll(bool allowOrbit,bool driving,bool mapOpen);
    void watchBenchmark(std::vector<drive::Action>& actions) { benchmark_=&actions; }
private:
    void openPad();
    void closePad();
    void padButtons(U8 button,bool pressed,bool driving,bool mapOpen,Input&);
    void padAxes(float dt,bool preview,bool driving,bool mapOpen,Input&);
    void stopOrbit() {
        if (relativeMouse_) SDL_SetRelativeMouseMode(0);
        dragButton_=0;
        relativeMouse_=false;
    }
    std::vector<drive::Action>* benchmark_{};
    rf::Platform& platform_;
    SDL_GameController* pad_{};
    int padInstance_=-1;
    std::chrono::steady_clock::time_point lastPoll_=std::chrono::steady_clock::now(),repeatAt_{};
    int padNavigate_{},padAdjust_{};
    U8 dragButton_{};
    int textKey_{};
    bool relativeMouse_{},mapHeld_{},startedTextInput_{};
    bool lookBackHeld_{},hornHeld_{};
    bool focused_=true,padViewHeld_{},padViewUsed_{};
};

} // namespace relay::app
