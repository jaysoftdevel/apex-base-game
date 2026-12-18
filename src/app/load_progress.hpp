#pragma once

#include <frontier/platform.hpp>
#include <jsd/game_shell.hpp>
#include "sdl_game.hpp"

namespace relay::app {

struct LoadingAborted { const char* message="Loading cancelled"; };

inline bool pollLoadEvents(const rf::Platform& platform,bool allowCancel=false,bool* screenshot=nullptr) {
    if (!platform.window && !allowCancel && !screenshot) return false;
    SDL_PumpEvents();
    constexpr int getEvent=2;
    SDL_Event event{};
    if (SDL_PeepEvents(&event,1,getEvent,vl::sdl::quit,vl::sdl::quit)>0)
        throw jsd::shell::StartupCancelled{};
    struct LoadInput { bool enabled; bool* screenshot; bool quit{},cancel{}; } input{allowCancel,screenshot};
    SDL_FilterEvents([](void* data,SDL_Event* queued) {
        auto& pending=*static_cast<LoadInput*>(data);
        if (queued->type==vl::sdl::window && queued->window.event==sdl::windowClose) {
            pending.quit=true;
            return 0;
        }
        if (pending.screenshot && queued->type==vl::sdl::keyDown &&
            queued->key.keysym.scancode==vl::sdl::key::f12) {
            *pending.screenshot|=!queued->key.repeat;
            return 0;
        }
        if (!pending.enabled) return 1;
        if (queued->type==vl::sdl::keyDown && queued->key.keysym.scancode==vl::sdl::key::esc) {
            pending.cancel|=!queued->key.repeat;
            return 0;
        }
        if (queued->type==sdl::controllerButtonDown && queued->cbutton.button==vl::sdl::pad::b) {
            pending.cancel=true;
            return 0;
        }
        return 1;
    },&input);
    if (input.quit) throw jsd::shell::StartupCancelled{};
    return input.cancel;
}

}
