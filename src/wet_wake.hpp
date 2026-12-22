#pragma once
#include <algorithm>
#include <cmath>

namespace relay::wet_wake {
struct Source {
    float speed{},depth{},load{},shear{},spray{},puddle{},atomization{},mistHz{};
};

inline float smoothStep(float a,float b,float x) {
    const float u=std::clamp((x-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}

// A contact sweeps a film of width w and depth d. Only part of that
// volume leaves the tread as airborne spray. Coefficients below map the
// water flux to a finite number of representative parcels per second.
inline Source sample(bool grounded,float loose,float depth,float width,float normalLoad,
                     float longitudinal,float lateral,float slip) {
    if (!grounded || loose>.38f || depth<=.00014f || normalLoad<=35.f || width<=0.f) return {};
    const float roadSpeed=std::hypot(longitudinal,lateral);
    const float spin=.44f*std::abs(slip)*(1.f-smoothStep(1.f,6.f,roadSpeed));
    const float speed=std::max(roadSpeed,spin);
    if (speed<=1.6f) return {};
    depth=std::min(depth,.036f);
    const float load=smoothStep(35.f,2700.f,normalLoad);
    const float shear=smoothStep(.6f,12.f,std::hypot(slip,lateral));
    const float wet=smoothStep(.00014f,.00053f,depth);
    const float litres=1000.f*depth*width*speed*std::sqrt(load);
    const float spray=wet*(1.f-1.f/(1.f+litres*.59f));
    const float puddle=smoothStep(.0013f,.011f,depth);
    const float atomization=smoothStep(3.2f,26.f,speed);
    const float mistHz=atomization*spray*(84.f+22.f*shear+13.f*puddle);
    return {speed,depth,load,shear,spray,puddle,atomization,mistHz};
}
inline constexpr unsigned trafficCount[]={2,3,5,8};
inline constexpr float reach[]={32.f,48.f,69.f,89.f};
inline constexpr unsigned budget[]={68,290,740,1410};
} // namespace relay::wet_wake
