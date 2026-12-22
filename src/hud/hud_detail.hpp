#pragma once

#include "hud.hpp"
#include "car_rating.hpp"

#include <string>

namespace relay::hud_detail {

inline constexpr Color lime{.79f,.99f,.29f,1}, white{.94f,.95f,.95f,1}, muted{.66f,.74f,.79f,1},
    faint{.50f,.60f,.66f,1}, ink{.028f,.037f,.047f,.92f}, rule{.28f,.38f,.43f,.65f},
    slate{.052f,.069f,.086f,.93f}, soft{.031f,.043f,.052f,.82f}, warning{1,.38f,.19f,1};

// With the nose up (+Z), camera right is -X. The model stores -X first
// on each axle. Read the wheels in driver-view FL, FR, RL, RR order.
inline constexpr std::array<unsigned,4> driverWheelOrder{1,0,3,2};

inline constexpr float drivingHudRight=1251.f,drivingStatusHeight=34.f;
inline constexpr float drivingRadioTop=drivingStatusHeight+9.f,drivingRadioHeight=26.f;
inline constexpr float drivingRightColumnTop=drivingRadioTop+drivingRadioHeight+8.f;
inline constexpr float minimapLeft=29.f,minimapTop=470.f,minimapWidth=180.f,minimapHeight=218.f;
inline constexpr float conditionTop=drivingRadioTop,conditionHeight=108.f,conditionWidth=210.f;
inline constexpr float standingsTop=conditionTop+conditionHeight+8.f;
inline constexpr float timingLeft=drivingHudRight-conditionWidth;
inline constexpr float telemetryWidth=142.f,telemetryLeft=985.f-telemetryWidth;
// Notifications share a column next to the minimap, above the key hints.
inline constexpr float drivingToastLeft=minimapLeft+minimapWidth+14.f;
inline constexpr float pinCaptionTop=minimapTop-23.f-5.f;
inline constexpr float drivingSongTop=minimapTop+minimapHeight-44.f-56.f;
inline constexpr float drivingCaptureTop=drivingSongTop-35.f-6.f;
static_assert(standingsTop+258.f+6.f<=minimapTop);
static_assert(drivingCaptureTop>pinCaptionTop+23.f && drivingSongTop+56.f<656.f);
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
void weatherIcon(gfx::Renderer&,Weather,bool day,float x,float y,Color);

inline std::string ratingLine(const CareerCarRating& rating) {
    return "CLASS "+std::to_string(rating.raceClass)+"   /   SCORE "+std::to_string(rating.score);
}

inline bool pointsAt(const UiInput& input,float x,float y,float w,float h) {
    return input.x>=x && input.x<x+w && input.y>=y && input.y<y+h;
}

} // namespace relay::hud_detail
