#pragma once

#include <frontier/sdl.hpp>
#include <bit>

// The engine exposes an SDL ABI subset. These are the additional calls used by the game.
struct SDL_DisplayMode {
    U32 format;
    int w,h,refresh_rate;
    void* driverdata;
};
struct SDL_Joystick;
extern "C" {
int SDL_InitSubSystem(U32 flags);
char* SDL_GetPrefPath(const char* organization,const char* application);
int SDL_GetWindowDisplayIndex(SDL_Window*);
int SDL_GetNumDisplayModes(int);
int SDL_GetDisplayMode(int display,int index,SDL_DisplayMode*);
int SDL_GetDesktopDisplayMode(int display,SDL_DisplayMode*);
int SDL_GetCurrentDisplayMode(int display,SDL_DisplayMode*);
int SDL_GetWindowDisplayMode(SDL_Window*,SDL_DisplayMode*);
int SDL_SetWindowDisplayMode(SDL_Window*,const SDL_DisplayMode*);
#ifndef _WIN32
int SDL_GL_GetSwapInterval();
#endif
void SDL_SetWindowResizable(SDL_Window*,int resizable);
void SDL_SetWindowSize(SDL_Window*,int width,int height);
int SDL_PushEvent(SDL_Event*);
void SDL_PumpEvents();
int SDL_PeepEvents(SDL_Event*,int,int,U32,U32);
void SDL_FilterEvents(int (*)(void*,SDL_Event*),void*);
int SDL_IsTextInputActive();
SDL_Joystick* SDL_GameControllerGetJoystick(SDL_GameController*);
int SDL_JoystickInstanceID(SDL_Joystick*);
}

namespace relay::sdl {
inline constexpr U16 audioFloat=std::endian::native==std::endian::little?0x8120:0x9120;
inline constexpr int allowFrequencyChange=1;
inline constexpr U8 windowFocusGained=12, windowClose=14, displayChanged=18;
inline constexpr U32 controllerButtonDown=0x651, controllerButtonUp=0x652;
inline constexpr U32 exclusiveFullscreen=1;
inline constexpr int keyF=9, keyL=15, keyM=16, keyO=18, keyT=23, keyF3=60, keyDelete=76, keypadEnter=88, rightMouse=3;
inline constexpr int keyEquals=46, keyHome=74, keypadMinus=86, keypadPlus=87;
inline constexpr U16 shiftMod=0x0003, commandMod=0x0fc0, modeMod=0x4000;
inline constexpr U16 rightAltMod=0x0200,leftAltOrGuiMod=0x0d00;
inline constexpr int controllerBack=4, rightStick=8;
}
