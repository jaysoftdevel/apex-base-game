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
    bool radioToggle{}, radioNext{}, radioStation{}, radioMute{};
};
class Controls {
public:
    explicit Controls(rf::Platform& platform);
    ~Controls();
    Input poll(bool allowOrbit,bool driving,bool mapOpen);
private:
    void openPad();
    void stopOrbit() {
        if (relativeMouse_) SDL_SetRelativeMouseMode(0);
        dragButton_=0;
        relativeMouse_=false;
    }
    rf::Platform& platform_;
    SDL_GameController* pad_{};
    U8 dragButton_{};
    int textKey_{};
    bool relativeMouse_{},mapHeld_{},startedTextInput_{};
    bool lookBackHeld_{},hornHeld_{};
};

} // namespace relay::app
