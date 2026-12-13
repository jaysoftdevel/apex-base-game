#include "hud_detail.hpp"

#include <cmath>

namespace relay {

using namespace hud_detail;

void Interface::careerStatus(const Career& profile,CareerCarRating rating,float integrity) {
    const auto& driver=careerProfile(profile.character());
    const unsigned level=profile.level();
    const unsigned previous=careerExperienceForLevel(level);
    const unsigned next=careerExperienceForLevel(level+1u);
    const float xp=level==careerMaximumLevel?1.f:float(profile.experience()-previous)/float(next-previous);
    const float body=rf::clamp(integrity);
    const Color condition=body<.25f?warning:body<.65f?Color{.99f,.69f,.31f,1.f}:Color{.55f,.89f,.73f,1.f};

    renderer_.roundedRect(29,4,1222,30,6.f,{.020f,.034f,.046f,.95f});
    renderer_.rect(39,10,3,18,driver.accent);
    for (const float x:{523.f,745.f,988.f}) renderer_.rect(x,10,1,18,rule);
    const auto meter=[&](float x,float width,float value,Color color) {
        renderer_.roundedRect(x,26,width,3,1.5f,rule);
        if (value>0.f) renderer_.roundedRect(x,26,width*value,3,1.5f,color);
    };

    const float nameSize=std::min(16.f,16.f*195.f/std::max(1.f,measure(driver.name,16.f,Display)));
    label(driver.name,50,8,nameSize,white,Display);
    label("LEVEL "+std::to_string(level),259,10,13,driver.accent,Mono);
    label(level==careerMaximumLevel?"MAX LEVEL":std::to_string(profile.experience()-previous)+" / "+
        std::to_string(next-previous)+" XP",347,8,11,muted,Mono);
    meter(346,158,xp,driver.accent);

    label("CASH",541,11,11,muted,Mono);
    right(dollars(profile.funds()),724,7,17,white,Display);
    label("CAR CLASS "+std::to_string(rating.raceClass),765,9,13,lime,Mono);
    right("SCORE "+std::to_string(rating.score),971,10,11,muted,Mono);
    label("BODY INTEGRITY",1007,8,11,muted,Mono);
    right(std::to_string(std::lround(100.f*body))+"%",1230,7,15,condition,Mono);
    meter(1006,223,body,condition);
}

} // namespace relay
