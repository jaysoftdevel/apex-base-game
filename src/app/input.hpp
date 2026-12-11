#pragma once

#include "hud.hpp"
#include "sdl_game.hpp"

namespace relay::app {

struct Input {
    UiInput ui;
    OrbitInput orbit;
    float gas{}, brake{}, steer{}, hand{}, overdrive{};
    int shift{};
    unsigned indicator{};
    bool quit{}, recover{}, camera{}, transmission{}, fps{}, map{}, lights{}, lostFocus{}, displayChanged{};
    bool digitalSteering{}, frontView{}, screenshot{}, horn{};
    bool radioToggle{}, radioNext{}, radioStation{};
};
class Controls {
public:
    explicit Controls(rf::Platform& platform) : platform_(platform) {
        if (SDL_InitSubSystem(vl::sdl::gameController)==0)
            openPad();
    }
    ~Controls() { stopOrbit(); if (pad_) SDL_GameControllerClose(pad_); }
    Input poll(bool allowOrbit,bool driving,bool mapOpen);
private:
    void openPad();
    void stopOrbit() {
        if (relativeMouse_) SDL_SetRelativeMouseMode(0);
        orbitHeld_=relativeMouse_=false;
    }
    rf::Platform& platform_;
    SDL_GameController* pad_{};
    bool orbitHeld_{}, relativeMouse_{},mapHeld_{};
    bool lookBackHeld_{},hornHeld_{};
};

} // namespace relay::app
