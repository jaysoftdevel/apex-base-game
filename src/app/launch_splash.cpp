#include "launch_splash.hpp"
#include "sdl_game.hpp"

#include <bit>
#include <cstdlib>

namespace relay::app {
namespace {
SDL_Surface* rgbaSurface(unsigned char* pixels,int width,int height) {
    constexpr bool little=std::endian::native==std::endian::little;
    return SDL_CreateRGBSurfaceFrom(pixels,width,height,32,
        width*4,little?0x000000ffu:0xff000000u,little?0x0000ff00u:0x00ff0000u,
        little?0x00ff0000u:0x0000ff00u,little?0xff000000u:0x000000ffu);
}
}

void configureWindowIdentity() {
#ifdef _WIN32
    // SDL registers the Win32 class on first video init. The shell and
    // window class share the multi-resolution resource in the executable.
    SDL_SetHintWithPriority("SDL_WINDOWS_INTRESOURCE_ICON","101",vl::sdl::overrideHint);
    SDL_SetHintWithPriority("SDL_WINDOWS_INTRESOURCE_ICON_SMALL","101",vl::sdl::overrideHint);
#else
    setenv("SDL_VIDEO_X11_WMCLASS","apex-relay",1);
    setenv("SDL_VIDEO_WAYLAND_WMCLASS","apex-relay",1);
#endif
}

void setWindowIcon(SDL_Window* window) {
#ifndef _WIN32
    if (!window) return;
    static constexpr unsigned char png[]={
#include "apex_icon.inc"
    };
    static auto icon=jsd::decodeImage(png);
    if (auto* surface=rgbaSurface(icon.rgba.data(),icon.width,icon.height)) {
        SDL_SetWindowIcon(window,surface);
        SDL_FreeSurface(surface);
    }
#else
    (void)window;
#endif
}

} // namespace relay::app
