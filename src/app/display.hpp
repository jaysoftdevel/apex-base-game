#pragma once

#include "graphics.hpp"
#include "sdl_game.hpp"

#include <frontier/platform.hpp>
#include <span>
#include <vector>

namespace relay::app {

bool fullscreen(const rf::Platform& platform);
#ifndef _WIN32
inline constexpr DisplaySize defaultWindowSize{1280,720};
std::vector<SDL_DisplayMode> displayModes(SDL_Window* window);
std::vector<DisplaySize> resolutionChoices(std::span<const SDL_DisplayMode> modes,DisplaySize defaultSize);
bool applyDisplay(rf::Platform& platform,DisplaySize size,bool isFullscreen);
#endif

} // namespace relay::app
