#pragma once

#include "hud.hpp"

#include <array>
#include <filesystem>
#include <span>
#include <optional>

namespace relay::app {

struct Preferences {
    MenuState menu;
    bool adaptivePerformance=true;
    std::array<Tune,carCount> tuning{};
    std::array<WorkshopProgress,carCount> workshop{};
    std::array<BodyProgress,carCount> body{};
    CameraView view=CameraView::Chase;
    std::optional<CarClass> savedModel;
};

std::filesystem::path userData();
void rememberCar(const std::filesystem::path& directory,CarClass car);
CarClass benchmarkCar(const std::filesystem::path& directory,std::optional<CarClass> savedModel,
                      CarClass fallback);
Preferences loadPreferences(const std::filesystem::path& path);
void writePreferences(const std::filesystem::path& file,const MenuState& menu,
    std::span<const Tune> tuning,std::span<const WorkshopProgress> workshop,
    CameraView view,std::span<const BodyProgress> body={});

} // namespace relay::app
