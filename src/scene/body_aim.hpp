#pragma once

#include "body_focus.hpp"
#include "body_pack.hpp"
#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

struct BodyAim {
    V3 center{},half{},direction{};
    float elevation{};
    float fov=38.f;
};

// Focus the actual attachment bounds. Axle and sill sets include both sides,
// so frame only the near component. Stock and pending assets use the chassis.
inline BodyAim bodyAim(const CarSpec& spec,BodyShot shot,float side,float rideOffset,
                       std::optional<BodyPackBounds> measured) {
    const auto length=spec.length,width=spec.width,height=spec.height;
    const auto front=spec.axlePosition(true),rear=spec.axlePosition(false);
    const auto sideX=.5f*side*width;
    BodyAim aim;
    switch (shot) {
    case BodyShot::FullFront: case BodyShot::FullRear:
        aim={{0,.50f*height,0},{width*.5f+.045f,height*.5f+.035f,length*.5f+.12f},
             {side*.90f,0,shot==BodyShot::FullFront?1.f:-1.f},.245f};
        break;
    case BodyShot::Front: case BodyShot::Rear: {
        const float sign=shot==BodyShot::Front?1.f:-1.f;
        aim={{0,.29f*height,.455f*length*sign},{.49f*width,.25f*height,.33f},
             {side*.25f,0,sign},.16f};
        if (measured) {
            aim.center=(measured->min+measured->max)*.5f;
            aim.half=(measured->max-measured->min)*.5f;
            aim.center.y+=.125f;
            aim.half.y+=.20f;
            aim.half.x+=.04f;
        }
        break;
    }
    case BodyShot::Sills:
        aim={{.89f*sideX,.24f,(front+rear)*.5f},{.16f,.24f,.5f*spec.wheelbase-.18f},
             {side,0,.33f},.155f};
        if (measured) {
            aim.center.x=(side>0?measured->max.x:measured->min.x)-side*.05f;
            aim.center.z=(measured->min.z+measured->max.z)*.5f;
            aim.half.z=(measured->max.z-measured->min.z)*.5f+.13f;
            aim.center.y=(measured->min.y+measured->max.y)*.5f+.08f;
            aim.half.y=(measured->max.y-measured->min.y)*.5f+.135f;
        }
        break;
    case BodyShot::Wing:
        aim={{0,.79f*height,-.445f*length},{.46f*width,.31f*height,.35f},
             {side*.58f,0,-1.f},.31f};
        if (measured) {
            aim.center=(measured->min+measured->max)*.5f;
            aim.half=(measured->max-measured->min)*.5f+V3{.07f,.115f,.12f};
        }
        break;
    case BodyShot::Hood:
        aim={{0,.52f*height,.315f*length},{.35f*width,.18f*height,.15f*length},
            {side*.29f,0,1.f},.82f};
        if (measured) {
            aim.center=(measured->min+measured->max)*.5f;
            aim.half=(measured->max-measured->min)*.5f+V3{.085f,.035f,.055f};
        }
        break;
    case BodyShot::Rim: case BodyShot::Arch: case BodyShot::RearArch: {
        const bool atFront=shot!=BodyShot::RearArch;
        const auto radius=spec.radius(atFront);
        const auto pad=shot==BodyShot::Rim?.018f:.155f;
        const float edge=measured?(side>0?measured->max.x:measured->min.x):
            side*(spec.track(atFront)+spec.tread(atFront))*.5f;
        aim={{edge,radius+pad,atFront?front:rear},{.10f,radius+pad,radius+pad},
            {side,0,atFront?.44f:-.44f},.24f};
        if (shot==BodyShot::Rim) rideOffset=0.f;
        break;
    }
    case BodyShot::Glass:
        aim={{.74f*sideX,height*.77f,-.04f*length},{.18f,.24f*height,.255f*length},
             {side,0,.33f},.16f};
        break;
    default: break;
    }
    aim.center.y+=rideOffset;
    return aim;
}

struct InspectionView { V3 eye,target; float fov; };

inline InspectionView inspectionView(const BodyAim& aim,float aspect,float turn,float tilt,
                                     float zoom,float x,float y) {
    const auto radial=rf::rotate(rf::normalized(aim.direction),turn);
    const float pitch=std::clamp(aim.elevation+tilt,.02f,1.35f);
    const auto outside=radial*std::cos(pitch)+V3{0,std::sin(pitch),0};
    const auto forward=outside*(-1.f);
    const auto right=rf::normalized(rf::cross(forward,{0,1,0}));
    const auto up=rf::cross(right,forward);
    const float fov=aim.fov;
    const float vertical=std::tan(fov*rf::pi/360.f),horizontal=vertical*std::max(.45f,aspect);

    // Perspective-fit every corner into the visible area between the
    // left menu, header and six kit inspection controls. Bias right so that
    // zooming in cannot hide the selected attachment behind the menu.
    float distance=1.1f;
    constexpr float bias=.29f,halfWidth=.60f,halfHeight=.63f;
    for (unsigned index=0;index<8;++index) {
        const V3 corner{index&1?aim.half.x:-aim.half.x,index&2?aim.half.y:-aim.half.y,
                        index&4?aim.half.z:-aim.half.z};
        const auto z=rf::dot(corner,forward);
        const auto u=rf::dot(corner,right)/horizontal;
        const auto v=rf::dot(corner,up)/vertical;
        distance=std::max({distance,(std::abs(u-bias*z)/halfWidth)-z,std::abs(v)/halfHeight-z});
    }
    distance*=zoom;
    const auto target=aim.center+right*(x-bias*horizontal*distance)+up*y;
    return {target+outside*distance,target,fov};
}

// Find an unobstructed view before applying the driver's zoom or orbit.
// In tight bays a service counter can be directly behind the parked car.
// Try both flanks, then a straighter sightline and a shorter lens.
template<class Clearance>
inline BodyAim workshopAim(BodyAim aim,float aspect,Clearance clearance) {
    const bool across=std::abs(aim.direction.x)>std::abs(aim.direction.z);
    auto best=aim;
    float reach=0.f;
    for (float lens:{38.f,45.f,52.f,59.f,67.f}) {
        for (float angle:{1.f,.64f,.35f,0.f}) {
            for (float side:{1.f,-1.f}) {
                auto trial=aim;
                trial.fov=lens;
                trial.direction.x*=side;
                if (across) {
                    trial.center.x*=side;
                    trial.direction.z*=angle;
                } else trial.direction.x*=angle;
                auto pose=inspectionView(trial,aspect,0,0,1,0,0);
                const auto fit=clearance(pose.eye,pose.target);
                if (fit>=.999f) return trial;
                if (fit>reach) { best=trial; reach=fit; }
            }
        }
    }
    return best;
}
}
