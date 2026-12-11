#pragma once

#include "hud.hpp"

#include <array>
#include <filesystem>
#include <span>

namespace relay::app {

struct Preferences {
    MenuState menu;
    bool adaptivePerformance=true;
    std::array<Tune,carCount> tuning{};
    std::array<WorkshopProgress,carCount> workshop{};
    std::array<BodyProgress,carCount> body{};
    CameraView view=CameraView::Chase;
};

std::filesystem::path userData();
Preferences loadPreferences(const std::filesystem::path& path);
void writePreferences(const std::filesystem::path& file,const MenuState& menu,
    std::span<const Tune> tuning,std::span<const WorkshopProgress> workshop,
    CameraView view,std::span<const BodyProgress> body={});

} // namespace relay::app
