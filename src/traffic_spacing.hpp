#pragma once

#include <algorithm>
#include <cmath>

namespace relay::trafficSpacing {

inline float followingSpeed(float gap,float follower,float leader,float braking,float wet) {
    constexpr float standstill=1.75f;
    const float available=std::max(0.f,gap-standstill);
    const float closing=std::max(0.f,follower-leader);
    const float usable=std::max(0.f,available-closing*.45f);
    const float safety=std::sqrt(leader*leader+2.f*braking*usable);
    const float flow=std::max(0.f,leader+(available-leader*(1.55f+.65f*wet))*.57f);
    return std::min(safety,flow);
}

inline bool mergeGapOpen(float along,float speed,float mergingSpeed,float seconds,float halfLengths,float wet) {
    const float atJoin=along+speed*seconds;
    const float headway=atJoin>=0.f?mergingSpeed*(.85f+.38f*wet):speed*(1.05f+.48f*wet);
    const float closing=atJoin>=0.f?std::max(0.f,mergingSpeed-speed):std::max(0.f,speed-mergingSpeed);
    return std::abs(atJoin)>=halfLengths+2.7f+headway+closing*.85f;
}

} // namespace relay::trafficSpacing
