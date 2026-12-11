#pragma once

#include <frontier/platform.hpp>
#include <jsd/game_shell.hpp>
#include "sdl_game.hpp"

namespace relay::app {

inline void pollLoadEvents(const rf::Platform& platform) {
    if (!platform.window) return;
    SDL_PumpEvents();
    constexpr int getEvent=2;
    SDL_Event event{};
    if (SDL_PeepEvents(&event,1,getEvent,vl::sdl::quit,vl::sdl::quit)>0)
        throw jsd::shell::StartupCancelled{};
    while (SDL_PeepEvents(&event,1,getEvent,vl::sdl::window,vl::sdl::window)>0) {
        if (event.window.event==sdl::windowClose) throw jsd::shell::StartupCancelled{};
    }
}

}
