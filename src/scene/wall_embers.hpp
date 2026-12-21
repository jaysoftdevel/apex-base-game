#pragma once

#include "race.hpp"

namespace relay::wall {

// Sliding work is proportional to the contact pressure times slip speed.
// Cold paint scuffs can make noise without throwing incandescent particles.
inline float heat(const WallContact& hit,float wetness,float metres) {
    const float work=rf::clamp((hit.speed*hit.load-.72f)/24.f);
    const float speed=rf::clamp((hit.speed-3.f)/9.f);
    const float exposed=rf::mix(.34f,1.f,rf::clamp(metres/1.6f));
    return std::sqrt(work)*speed*exposed*(1.f-.54f*wetness);
}

inline unsigned emitted(float rate,float dt,float& carry) {
    const float count=carry+std::max(0.f,rate*dt);
    const auto n=unsigned(count);
    carry=count-float(n);
    return n;
}

// A hot chip shifts from pale gold through amber to a dull red as the
// emission falls. The shape and hot tip are shaded in the particle pass.
inline Color temperature(float age,float gain) {
    const float heat=1.f-rf::clamp(age);
    const float hot=heat*heat;
    return {gain*(.62f+6.85f*heat),gain*(.035f+3.46f*hot),gain*(.009f+1.14f*hot*hot),.91f};
}

inline void integrate(V3& position,V3& velocity,float dt,float drag,float floor,float& ageSeconds) {
    const auto initial=velocity;
    velocity=initial*std::exp(-drag*dt)+V3{0,-9.81f*dt,0};
    position+=(initial+velocity)*(.5f*dt);
    if (position.y<floor) {
        position.y=floor;
        if (velocity.y<0.f) {
            velocity={velocity.x*.66f,-velocity.y*.34f,velocity.z*.66f};
            // A skid loses heat rapidly, particularly at the second hop.
            ageSeconds+=velocity.y<.46f?.074f:.022f;
        }
    }
}

} // namespace relay::wall
