#pragma once

#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

struct LiftPose {
    float height{},streetDoor{},platformDoor{};
};

// Stop at each sill, slide the facing pair of doors, then start the next
// journey. The cubic travel curve has zero velocity at both landings.
inline LiftPose liftPose(double seconds,float rise,unsigned station) {
    constexpr double dwell=6.;
    const double travel=std::max(5.,double(rise)/1.20);
    const double halfCycle=dwell+travel;
    double phase=std::fmod(seconds+double(station)*4.7,2.*halfCycle);
    if (phase<0.) phase+=2.*halfCycle;
    const bool down=phase>=halfCycle;
    const double t=down?phase-halfCycle:phase;
    const auto ease=[](double fraction) {
        const float u=float(std::clamp(fraction,0.,1.));
        return u*u*(3.f-2.f*u);
    };
    const float open=ease((std::min(t,dwell-t)-.35)/.95);
    const float progress=ease((t-dwell)/travel);
    return {rise*(down?1.f-progress:progress),down?0.f:open,down?open:0.f};
}

} // namespace relay::scene_detail
