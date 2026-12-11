#include "game.hpp"
#include "display.hpp"

namespace relay::app {

void Game::toggleFps() {
    menu_.showFps=!menu_.showFps;
    frameRate_.reset();
    savePrefs();
}
void Game::toggleTransmission() {
    menu_.automaticTransmission=!menu_.automaticTransmission;
    if (race_) race_->racers.front().vehicle.setAutomatic(menu_.automaticTransmission);
    savePrefs();
}

void Game::toggleFullscreen() {
#ifdef _WIN32
    const bool changed=platform_.setFullscreen(!menu_.fullscreen);
    if (changed && !platform_.isFullscreen()) SDL_SetWindowResizable(platform_.window,1);
#else
    const bool changed=applyDisplay(platform_,menu_.resolution,!menu_.fullscreen);
#endif
    if (!changed) {
        menu_.status="The display rejected that mode.";
        return;
    }
    menu_.fullscreen=fullscreen(platform_);
    menu_.benchmark.clear();
    frameRate_.reset();
    scene_.cameraCut();
}
void Game::toggleVSync() {
    if (platform_.setVSync(!menu_.vsync)) {
        menu_.vsync=!menu_.vsync;
        frameRate_.reset();
    } else menu_.status="Vertical sync is unavailable in this display mode.";
}
#ifndef _WIN32
void Game::cycleResolution(int direction) {
    const auto modes=displayModes(platform_.window);
    DisplaySize defaultSize=defaultWindowSize;
    if (menu_.fullscreen && platform_.window) {
        SDL_DisplayMode desktop{};
        const int display=SDL_GetWindowDisplayIndex(platform_.window);
        if (display>=0 && SDL_GetDesktopDisplayMode(display,&desktop)==0) defaultSize={desktop.w,desktop.h};
    }
    const auto choices=resolutionChoices(modes,defaultSize);
    const auto existing=std::find(choices.begin(),choices.end(),menu_.selectedResolution);
    const auto current=existing==choices.end()?std::find(choices.begin(),choices.end(),DisplaySize{}):existing;
    const auto index=unsigned(current-choices.begin());
    menu_.selectedResolution=choices[cycle(index,direction,unsigned(choices.size()))];
}
void Game::applyResolution() {
    if (!applyDisplay(platform_,menu_.selectedResolution,menu_.fullscreen)) {
        menu_.status="The display rejected that resolution.";
        return;
    }
    menu_.resolution=menu_.selectedResolution;
    menu_.benchmark.clear();
    frameRate_.reset();
    scene_.cameraCut();
}
#endif
void Game::actGraphics(Choice choice) {
    if (choice.row<0) return;
    menu_.status.clear();
    const auto rows=graphicsRows();
    const int count=int(rows.size());
    if (choice.row==count+2) {
        show(Screen::Settings);
        return;
    }
    if (choice.row==0 || choice.row==count+1) {
        if (choice.row!=0) menu_.preset=GraphicsPreset::Performance;
        else menu_.preset=nextPreset(menu_.preset,choice.direction);
        menu_.graphics=graphics(menu_.preset,menu_.graphicsTier);
        menu_.benchmark.clear();
        setGraphics();
        savePrefs();
        return;
    }
    if (choice.row>int(rows.size())) return;
    const auto field=rows[std::size_t(choice.row-1)].field;
    using F=GraphicsField;
    switch (field) {
    case F::DisplayMode: toggleFullscreen(); break;
    case F::VSync: toggleVSync(); break;
#ifndef _WIN32
    case F::Resolution: cycleResolution(choice.direction); return;
    case F::ApplyResolution: applyResolution(); break;
#endif
    default:
        if (!changeGraphics(field,menu_.graphics,choice.direction)) return;
        menu_.benchmark.clear();
        setGraphics();
        break;
    }
    savePrefs();
}

} // namespace relay::app
