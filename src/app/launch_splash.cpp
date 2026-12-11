#include "launch_splash.hpp"
#include "sdl_game.hpp"

#include <bit>
#include <utility>

extern "C" {
SDL_Surface* SDL_GetWindowSurface(SDL_Window*);
int SDL_UpdateWindowSurface(SDL_Window*);
int SDL_UpperBlitScaled(SDL_Surface*,const SDL_Rect*,SDL_Surface*,SDL_Rect*);
}

namespace relay::app {

LaunchSplash::LaunchSplash(const std::filesystem::path& install) {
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
    try {
        std::error_code error;
        const auto sidecar=install/"startup-splash.jpg";
        const auto path=std::filesystem::is_regular_file(sidecar,error)?sidecar:
            install/"assets"/"startup"/"night-grid.jpg";
        artwork_=jsd::loadImage(path);
    } catch (const std::exception&) {
        // The game can still draw its fallback and validate its runtime asset packs.
    }
    if (!window_ || artwork_.rgba.empty()) return;

    constexpr bool little=std::endian::native==std::endian::little;
    SDL_Surface* picture=SDL_CreateRGBSurfaceFrom(artwork_.rgba.data(),artwork_.width,artwork_.height,32,
        artwork_.width*4,little?0x000000ffu:0xff000000u,little?0x0000ff00u:0x00ff0000u,
        little?0x00ff0000u:0x0000ff00u,little?0xff000000u:0x000000ffu);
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

jsd::Image LaunchSplash::takeArtwork() { return std::move(artwork_); }

} // namespace relay::app
