#pragma once

#include <frontier/platform.hpp>
#include <jsd/game_shell.hpp>
#include "sdl_game.hpp"

namespace relay::app {

struct LoadingAborted {};

inline bool pollLoadEvents(const rf::Platform& platform,bool allowEscape=false) {
    if (!platform.window && !allowEscape) return false;
    SDL_PumpEvents();
    constexpr int getEvent=2;
    SDL_Event event{};
    if (SDL_PeepEvents(&event,1,getEvent,vl::sdl::quit,vl::sdl::quit)>0)
        throw jsd::shell::StartupCancelled{};
    while (SDL_PeepEvents(&event,1,getEvent,vl::sdl::window,vl::sdl::window)>0) {
        if (event.window.event==sdl::windowClose) throw jsd::shell::StartupCancelled{};
    }
    bool escape=false;
    if (allowEscape) SDL_FilterEvents([](void* data,SDL_Event* queued) {
        if (queued->type!=vl::sdl::keyDown || queued->key.keysym.scancode!=vl::sdl::key::esc) return 1;
        if (!queued->key.repeat) *static_cast<bool*>(data)=true;
        return 0;
    },&escape);
    return escape;
}

}
