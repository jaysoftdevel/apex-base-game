#pragma once

#include "draw_helpers.hpp"
#include "view_bounds.hpp"
#include <array>
#include <cstdint>

namespace relay::scene_detail {

// The phase is tied to the vent coordinates, never to its streaming order.
inline unsigned ventSeed(V3 p) {
    auto h=unsigned(std::lround(8.f*p.x))*0x9e3779b9u ^ unsigned(std::lround(8.f*p.z))*0x85ebca6bu;
    h=(h^(h>>16u))*0x7feb352du;
    h=(h^(h>>15u))*0x846ca68bu;
    return h^(h>>16u);
}

inline void appendManholeSteam(std::vector<gfx::ParticleSprite>& sprites,const ViewBounds& view,
        const WorldArt& world,V3 wind,double seconds,float intensity,unsigned quality) {
    if (intensity<.005f || !quality || world.manholeVents.empty()) return;
    const unsigned limit=quality>=3u?3u:quality==2u?2u:1u;
    const unsigned count=quality>=3u?10u:quality==2u?8u:6u;
    constexpr float reach=42.f;
    struct Candidate { float range; V3 vent; float phase,duration; unsigned seed; };
    std::array<Candidate,4> active{};
    unsigned found=0;
    world.ventVisibility.query([&](const rf::VisibilityBounds& b) {
        return b.distanceSquared(view.origin)<reach*reach && view.frustum.intersects(b);
    },[&](unsigned index,const rf::VisibilityBounds& b) {
        const V3 vent=world.manholeVents[index];
        const float distance=rf::distance(vent,view.origin);
        if (distance>=reach || distance<1.10f || !view.frustum.intersects(b)) return;
        const unsigned seed=ventSeed(vent);
        const float period=18.f+float(seed&255u)*.064f;
        const float duration=2.65f+.007f*float((seed>>8u)&255u);
        // Sample a burst in simulation time so pausing or reloading a tile
        // does not restart the plume. Retain the drifting tail after shutoff.
        const float phase=float(std::fmod(seconds+double(seed>>16u)*(period/65536.),double(period)));
        if (phase>=duration+1.85f) return;
        unsigned at=0;
        while (at<found && active[at].range<=distance) ++at;
        if (at>limit) return;
        found=std::min(found+1u,limit+1u);
        for (auto k=found-1u;k>at;--k) active[k]=active[k-1u];
        active[at]={distance,vent,phase,duration,seed};
    });
    if (!found) return;
    const float boundary=found>limit?active[limit].range:reach;
    const V3 drift=V3{wind.x,0,wind.z}*std::min(.105f,.76f/std::max(.01f,rf::length(wind)));
    for (unsigned n=0;n<std::min(found,limit);++n) {
        const auto& v=active[n];
        const float weight=intensity*smooth(1.1f,3.8f,v.range)*smooth(0.f,6.f,boundary-v.range)*
            (1.f-smooth(24.f,reach,v.range));
        if (weight<.01f) continue;
        const float lifetime=1.42f+.0016f*float((v.seed>>4u)&255u);
        const float rotation=6.2831853f*float(v.seed&1023u)/1024.f;
        for (unsigned i=0;i<count;++i) {
            const float cycles=v.phase/lifetime+float(i)/float(count);
            const float age=cycles-std::floor(cycles);
            const float birth=v.phase-age*lifetime;
            if (birth<0.f || birth>=v.duration) continue;
            const float strength=smooth(0.f,.46f,birth)*(1.f-smooth(v.duration-.71f,v.duration,birth));
            const float alpha=.198f*weight*strength*smooth(.0f,.14f,age)*(1.f-smooth(.34f,1.f,age));
            if (alpha<.004f) continue;
            const float angle=rotation+birth*5.36f+age*1.6f;
            const auto swirl=V3{std::cos(angle),0,std::sin(angle)}*(.046f+age*.117f);
            const float height=.038f+age*(1.71f-.395f*age);
            const auto center=v.vent+swirl+drift*(age*age)+V3{0,height,0};
            const float radius=.087f+.34f*age+.032f*std::sin(angle);
            // Condensed water uses the lit mist path. The current light grid
            // supplies headlamps, signals and streetlights at each fragment.
            sprites.push_back({center,{0,.93f,0},{.91f,.93f,.94f,alpha},
                radius,angle,.21f,.14f,age,gfx::ParticleStyle::WaterMist,{}});
        }
    }
}

} // namespace relay::scene_detail
