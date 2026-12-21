#pragma once

#include "hud.hpp"
#include "car_rating.hpp"

#include <string>

namespace relay::hud_detail {

inline constexpr Color lime{.79f,.99f,.29f,1}, white{.94f,.95f,.95f,1}, muted{.66f,.74f,.79f,1},
    faint{.50f,.60f,.66f,1}, ink{.028f,.037f,.047f,.92f}, rule{.28f,.38f,.43f,.65f},
    slate{.052f,.069f,.086f,.93f}, soft{.031f,.043f,.052f,.82f}, warning{1,.38f,.19f,1};

inline constexpr float drivingHudRight=1251.f,drivingRadioTop=7.f,drivingRadioHeight=26.f;
inline constexpr float drivingRightColumnTop=drivingRadioTop+drivingRadioHeight+9.f;
inline constexpr float freeRoamStatusTop=7.f,freeRoamStatusHeight=33.f;
inline constexpr float minimapLeft=29.f,minimapTop=470.f,minimapWidth=198.f,minimapHeight=218.f;
inline constexpr float drivingFpsTop=minimapTop+minimapHeight+8.f;

std::string recordTime(unsigned milliseconds);
std::string timeText(float seconds);
std::string decimal(float number,int precision=1);
std::string trackDistance(float metres,UnitSystem system);
std::string routeDistance(float metres,UnitSystem system);
std::string odometer(unsigned km,UnitSystem system);
std::string fuelText(float litres,UnitSystem system);
std::string upper(std::string_view text);
std::string gearLabel(int gear);
std::string driverName(unsigned id);
void weatherIcon(gfx::Renderer&,Weather,bool day,float x,float y,Color);

inline std::string ratingLine(const CareerCarRating& rating) {
    return "CLASS "+std::to_string(rating.raceClass)+"   /   SCORE "+std::to_string(rating.score);
}

inline bool pointsAt(const UiInput& input,float x,float y,float w,float h) {
    return input.x>=x && input.x<x+w && input.y>=y && input.y<y+h;
}

} // namespace relay::hud_detail
