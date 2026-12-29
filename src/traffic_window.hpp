#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace relay::traffic_detail {
// All distances are metres. New forward traffic is established before the
// body draw range, even allowing for the chase camera and one spawn tick.
struct Window {
    float local,retire,body,forwardStart,forwardEnd,interval;
    unsigned reserved;
};
inline constexpr Window window(bool motorway,float speed,float previousBody=0.f) {
    const float t=std::clamp((speed-12.f)/48.f,0.f,1.f);
    const float flow=t*t*(3.f-2.f*t);
    const float local=motorway?320.f:257.f;
    const float desired=motorway?254.f+166.f*flow:182.f+138.f*flow;
    const float interval=.31f-.13f*flow;
    // Do not collapse the draw horizon on a brief lift or ramp crossing.
    const float body=std::max(desired,previousBody-36.f*interval);
    const float start=std::max(local+8.f,body+58.f);
    const float end=start+(motorway?100.f:82.f);
    return {local,std::max((motorway?560.f:404.f)+156.f*flow,end+52.f),
            body,start,end,interval,5u+unsigned(4.f*flow)};
}
// Stratify the weighted tickets so the loader and the simulation agree
// without keeping the full playable catalog resident in an open world.
inline constexpr std::size_t visitorTicket(std::size_t slots,unsigned seed,unsigned i,unsigned n) {
    return (std::size_t(seed)%slots+(slots*i)/n)%slots;
}
} // namespace relay::traffic_detail
