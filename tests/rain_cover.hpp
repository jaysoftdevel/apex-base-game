#pragma once

#include "scene/minimal_rain.hpp"
#include "scene/windshield_weather.hpp"
#include <stdexcept>

namespace relay {

inline void testRainCover() {
    using namespace scene_detail;
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    RainCover cover;
    // Sloping roof across negative and positive grid cells. A high flyover
    // above one end must not steal rain from the open part of the lower deck.
    cover.addQuad({-16,4,-3},{-16,4,3},{16,8,3},{16,8,-3});
    cover.addRoof({-10,52,0},{4,0,0},{0,0,4});
    check(cover.blocks({0,5.99f,0}) && !cover.blocks({0,6.01f,0}) &&
          cover.blocks({-10,7,0}) && !cover.blocks({-10,53,0}) &&
          !cover.blocks({11,7.40f,0}) && cover.blocks({11,7.32f,0}),
          "Rain cover ignored the local slope, stacked deck or open top");
    check(cover.blocks({-16,2,0}) && !cover.blocks({-16.05f,2,0}) && cover.blocks({-16.05f,2,0},.1f),
          "A roof seam or neighbouring rain cell leaked");
    gfx::ParticleSprite drop;
    drop.style=gfx::ParticleStyle::Rain;
    drop.velocity={1,-14,0};
    drop.stretch=.7f;
    drop.size=.02f;
    drop.position={0,6.08f,0};
    check(rainStreakBlocked(cover,drop),"The stretched end of a streak pierced the roof");
    drop.position.y=7.f;
    check(!rainStreakBlocked(cover,drop),"Rain above an exposed deck was removed");
    // Minimal streaks exist at three depths. Keep the two open layers while
    // the camera and first layer are covered, then cover the entire view.
    const gfx::Camera eye{{0,1.8f,0},{0,0,1},48.f,.08f};
    const ViewBounds view(eye,16.f/9.f);
    WeatherFrame weather;
    weather.rain=weather.wetness=1.f;
    weather.seconds=88321.25;
    RainCover roofs;
    const auto shower=[&]() {
        std::vector<gfx::ParticleSprite> sprites;
        appendMinimalRain(sprites,view,weather,{0,0,38},1.f,0.f,&roofs);
        return sprites;
    };
    const auto all=shower();
    roofs.addRoof({0,10,0},{25,0,0},{0,0,5.5f});
    const auto edge=shower();
    check(!edge.empty() && edge.size()<all.size(),"Partial rain cover cut off the entire scene or let every drop through");
    for (const auto& s:edge) check(s.position.z>5.5f,"Covered camera still has rain in front of it");
    roofs.addRoof({0,10,11},{25,0,0},{0,0,6});
    check(shower().empty(),"Minimal rain penetrated full cover");
    WindshieldWeather glass;
    for (int i=0;i<20;++i) glass.advance(1.f,28.f,.05f);
    const auto initial=glass.effect({},{},0.f);
    for (int i=0;i<40;++i) glass.advance(0.f,28.f,.05f);
    const auto sheltered=glass.effect({},{},0.f);
    check(initial.coverage>.7f && sheltered.coverage>0.f && sheltered.coverage<initial.coverage &&
        sheltered.wiperPhase<0.f,"Windshield under cover lost existing water or kept receiving rain");
}

} // namespace relay
