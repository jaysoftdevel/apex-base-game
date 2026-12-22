#include "launch_splash.hpp"
#include "sdl_game.hpp"
#include "screenshot.hpp"

#include <bit>
#include <cstdlib>
#include <utility>

extern "C" {
U32 SDL_GetWindowID(SDL_Window*);
SDL_Surface* SDL_GetWindowSurface(SDL_Window*);
int SDL_UpdateWindowSurface(SDL_Window*);
int SDL_UpperBlitScaled(SDL_Surface*,const SDL_Rect*,SDL_Surface*,SDL_Rect*);
}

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

LaunchSplash::LaunchSplash(jsd::Image artwork) : artwork_(std::move(artwork)) {
    SDL_SetMainReady();
#ifdef _WIN32
    // Set the same DPI policy as Platform before SDL initializes video.
    SDL_SetHintWithPriority("SDL_WINDOWS_DPI_AWARENESS","permonitorv2",vl::sdl::overrideHint);
    SDL_SetHintWithPriority("SDL_WINDOWS_DPI_SCALING","0",vl::sdl::overrideHint);
#endif
    if (SDL_InitSubSystem(vl::sdl::video)<0) return;
    video_=true;
    // SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_SKIP_TASKBAR.
    constexpr U32 style=0x10u|0x8000u|0x10000u;
    window_=SDL_CreateWindow("Apex Relay",vl::sdl::centered,vl::sdl::centered,768,432,style|vl::sdl::hidden);
    setWindowIcon(window_);
    if (!window_ || artwork_.rgba.empty()) return;

    auto* picture=rgbaSurface(artwork_.rgba.data(),artwork_.width,artwork_.height);
    if (!picture) return;
    constexpr char accelerationHint[]="SDL_FRAMEBUFFER_ACCELERATION";
    const auto* previous=SDL_GetHint(accelerationHint);
    const auto previousHint=previous?std::optional<std::string>(previous):std::nullopt;
    SDL_SetHintWithPriority(accelerationHint,"0",vl::sdl::overrideHint);
    if (auto* surface=SDL_GetWindowSurface(window_);
        surface && SDL_UpperBlitScaled(picture,nullptr,surface,nullptr)==0) {
        SDL_ShowWindow(window_);
        SDL_PumpEvents();
        if (auto* shown=SDL_GetWindowSurface(window_)) {
            SDL_UpperBlitScaled(picture,nullptr,shown,nullptr);
            SDL_UpdateWindowSurface(window_);
        }
    }
    if (previousHint)
        SDL_SetHintWithPriority(accelerationHint,previousHint->c_str(),vl::sdl::overrideHint);
    else SDL_ResetHint(accelerationHint);
    SDL_FreeSurface(picture);
}

LaunchSplash::~LaunchSplash() {
    if (window_) SDL_DestroyWindow(window_);
    if (video_) SDL_QuitSubSystem(vl::sdl::video);
}

void LaunchSplash::capturePending(ScreenshotWriter& writer) {
    // The splash uses an SDL software surface before the engine has a swap
    // chain. Keep events addressed to the new game window in the queue.
    if (!window_ || artwork_.rgba.empty()) return;
    SDL_PumpEvents();
    struct Request { U32 window; bool pressed{}; } request{SDL_GetWindowID(window_)};
    SDL_FilterEvents([](void* data,SDL_Event* event) {
        auto& pending=*static_cast<Request*>(data);
        if (event->type!=vl::sdl::keyDown || event->key.windowID!=pending.window ||
            event->key.keysym.scancode!=vl::sdl::key::f12) return 1;
        pending.pressed|=!event->key.repeat;
        return 0;
    },&request);
    if (!request.pressed) return;
    writer.submit([this] {
        rf::gfx::FramePixels frame;
#ifdef _WIN32
        SDL_GetWindowSizeInPixels(window_,&frame.width,&frame.height);
#else
        SDL_GetWindowSize(window_,&frame.width,&frame.height);
#endif
        auto* shown=SDL_GetWindowSurface(window_);
        if (!shown || frame.width<=0 || frame.height<=0)
            throw std::runtime_error("Splash surface unavailable");
        frame.rgba.resize(std::size_t(frame.width)*frame.height*4u);
        auto* pixels=rgbaSurface(frame.rgba.data(),frame.width,frame.height);
        if (!pixels) throw std::runtime_error(SDL_GetError());
        const int result=SDL_UpperBlitScaled(shown,nullptr,pixels,nullptr);
        SDL_FreeSurface(pixels);
        if (result<0) throw std::runtime_error(SDL_GetError());
        return frame;
    });
}

jsd::Image LaunchSplash::takeArtwork() { return std::move(artwork_); }

} // namespace relay::app
