#include "display.hpp"

#include <algorithm>
#include <tuple>

namespace relay::app {

bool fullscreen(const rf::Platform& platform) {
    return platform.window && (SDL_GetWindowFlags(platform.window)&sdl::exclusiveFullscreen)!=0;
}
#ifndef _WIN32
namespace {
auto resolutionOrder(int width,int height) {
    return std::tuple{int64_t(width)*height,width,height};
}
}
std::vector<SDL_DisplayMode> displayModes(SDL_Window* window) {
    std::vector<SDL_DisplayMode> modes;
    if (!window) return modes;
    const int display=SDL_GetWindowDisplayIndex(window);
    const int count=display<0?0:SDL_GetNumDisplayModes(display);
    for (int i=0;i<count;++i) {
        SDL_DisplayMode mode{};
        if (SDL_GetDisplayMode(display,i,&mode)!=0 || mode.w<960 || mode.h<540) continue;
        const auto match=std::find_if(modes.begin(),modes.end(),[&](const auto& old){return old.w==mode.w && old.h==mode.h;});
        if (match==modes.end()) modes.push_back(mode);
        else if (mode.refresh_rate>match->refresh_rate) *match=mode;
    }
    std::sort(modes.begin(),modes.end(),[](const auto& a,const auto& b){
        return resolutionOrder(a.w,a.h)<resolutionOrder(b.w,b.h);
    });
    return modes;
}
std::vector<DisplaySize> resolutionChoices(std::span<const SDL_DisplayMode> modes,DisplaySize defaultSize) {
    std::vector<DisplaySize> choices;
    choices.reserve(modes.size()+1);
    for (const auto& mode:modes) choices.push_back({mode.w,mode.h});
    const auto defaultAt=std::upper_bound(choices.begin(),choices.end(),defaultSize,[](DisplaySize a,DisplaySize b){
        return resolutionOrder(a.width,a.height)<resolutionOrder(b.width,b.height);
    });
    choices.insert(defaultAt,DisplaySize{});
    return choices;
}
bool applyDisplay(rf::Platform& platform,DisplaySize size,bool isFullscreen) {
    auto* window=platform.window;
    if (!window) return false;
    const auto modes=displayModes(window);
    const auto mode=std::find_if(modes.begin(),modes.end(),[&](const auto& candidate){return candidate.w==size.width && candidate.h==size.height;});
    if (size.width>0 && mode==modes.end()) return false;
    if (isFullscreen && mode!=modes.end()) {
        SDL_DisplayMode previous{};
        const bool hadMode=SDL_GetWindowDisplayMode(window,&previous)==0;
        if (SDL_SetWindowDisplayMode(window,&*mode)!=0) return false;
        if (SDL_SetWindowFullscreen(window,sdl::exclusiveFullscreen)!=0) {
            SDL_SetWindowDisplayMode(window,hadMode?&previous:nullptr);
            return false;
        }
    } else {
        if (!platform.setFullscreen(isFullscreen)) return false;
        SDL_SetWindowDisplayMode(window,nullptr);
        if (!isFullscreen) {
            SDL_SetWindowResizable(window,1);
            const auto windowSize=size.width>0?size:defaultWindowSize;
            SDL_SetWindowSize(window,windowSize.width,windowSize.height);
        }
    }
    platform.dimensions();
    return true;
}
#endif

} // namespace relay::app
