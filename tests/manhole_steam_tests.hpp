#pragma once

#include "scene/steam_budget.hpp"
#include "scene/manhole_steam.hpp"
#include <memory>
#include <stdexcept>

namespace relay::test {

inline void ventSteam() {
    using namespace scene_detail;
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    SteamBudget budget;
    gfx::Statistics stats{};
    stats.frameId=1;
    stats.cpuMilliseconds=4.;
    const auto sustain=[&](float dt=1.f/60.f) {
        float gain=0.f;
        for (unsigned i=0;i<64u;++i) {
            stats.gpuTimingFrameId=stats.frameId++;
            gain=budget.sample(stats,dt,60);
        }
        return gain;
    };
    stats.gpuMilliseconds=8.;
    check(budget.sample(stats,.01f,60)==0.f && sustain()==1.f,"Steam must wait for sustained idle capacity");
    stats.gpuMilliseconds=17.;
    check(budget.sample(stats,.016f,60)==0.f,"Steam survived a GPU deadline miss");
    stats.gpuMilliseconds=7.;
    stats.gpuBudgetLevel=1;
    check(sustain()==0.f,"Steam ran during quality shedding");
    stats.gpuBudgetLevel=0;
    stats.pendingVisibleTextures=1;
    check(sustain()==0.f,"Steam competed with visible texture streaming");
    stats.pendingVisibleTextures=0;
    stats.gpuMilliseconds=0.;
    check(sustain(.021f)==0.f && sustain(.010f)>0.f,"Untimed GPU fallback ignored frame intervals");
    stats.gpuTimingFrameId=stats.frameId-12u;
    stats.gpuMilliseconds=3.;
    check(budget.sample(stats,.02f,60)==0.f,"Stale timing masked an overloaded frame");

    auto world=std::make_unique<WorldArt>();
    const gfx::Camera cam{{0,1.2f,0},{0,0,1},66.f,.1f};
    const ViewBounds view{cam,16.f/9.f};
    const V3 vent{1,0,8};
    world->manholeVents={vent,{0,0,-12},{0,0,70}};
    world->ventVisibility.build(3,[&](unsigned i) {
        return rf::VisibilityBounds{world->manholeVents[i]+V3{0,.92f,0},{1.58f,1.05f,1.58f}};
    });
    const auto burst=[&](double seconds,float weight,unsigned tier) {
        std::vector<gfx::ParticleSprite> sprites;
        appendManholeSteam(sprites,view,*world,{3,0,-1},seconds,weight,tier);
        return sprites;
    };
    unsigned lit=0,quiet=0;
    for (unsigned i=0;i<900;++i) {
        const double seconds=i*.1;
        const auto plume=burst(seconds,1,3);
        if (plume.empty()) { ++quiet; continue; }
        ++lit;
        const auto replay=burst(seconds,1,3);
        check(plume.size()<=10u && plume.size()==replay.size() && burst(seconds,0,3).empty() &&
              burst(seconds,1,0).empty(),"Budget or pause changed the steam sequence");
        for (unsigned j=0;j<plume.size();++j) {
            const auto& p=plume[j];
            check(p.style==gfx::ParticleStyle::WaterMist && rf::flatDistance(p.position,vent)<1.f &&
                p.position.y>.0f && p.position.y<1.6f && p.color.a<.2f &&
                rf::distance(p.position,replay[j].position)==0.f,
                "Steam left its vent, changed while paused, or bypassed mist lighting");
        }
    }
    check(quiet>lit*2 && lit>55,"Vent should pulse occasionally at night");
}

} // namespace relay::test
