#pragma once

#include <jsd/assets.hpp>

namespace relay::app {

class ScreenshotWriter;
void configureWindowIdentity();
void setWindowIcon(SDL_Window* window);

// The launch window uses an SDL surface and is visible during GPU initialization.
class LaunchSplash {
public:
    explicit LaunchSplash(jsd::Image artwork);
    ~LaunchSplash();
    LaunchSplash(const LaunchSplash&)=delete;
    LaunchSplash& operator=(const LaunchSplash&)=delete;
    void capturePending(ScreenshotWriter&);
    jsd::Image takeArtwork();

private:
    SDL_Window* window_{};
    bool video_{};
    jsd::Image artwork_;
};

} // namespace relay::app
