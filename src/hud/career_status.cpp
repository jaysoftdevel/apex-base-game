#include "hud_detail.hpp"

#include <cmath>

namespace relay {

using namespace hud_detail;

void Interface::freeRoamStatus(const Career* profile,CareerCarRating rating,float integrity) {
    const auto accent=profile?careerProfile(profile->character()).accent:muted;
    const bool classCapped=rating.raceClass>=rating.classLimit;
    const unsigned classFloor=(rating.raceClass-1u)*ratingPointsPerClass;
    const float performance=classCapped?1.f:float(rating.performanceScore-classFloor)/float(ratingPointsPerClass);
    const float health=rf::clamp(integrity);
    const Color condition=health<.25f?warning:health<.65f?Color{.99f,.69f,.31f,1.f}:Color{.55f,.89f,.73f,1.f};
    constexpr float labelY=freeRoamStatusTop+4.f,meterY=freeRoamStatusTop+22.f;
    renderer_.roundedRect(29,freeRoamStatusTop,profile?957.f:749.f,freeRoamStatusHeight,6.f,
        {.018f,.031f,.043f,.91f});
    for (const float x:{291.f,589.f}) renderer_.rect(x,freeRoamStatusTop+6.f,1,21,rule);
    const auto meter=[&](float x,float width,float value,Color color) {
        renderer_.roundedRect(x,meterY,width,4.f,2.f,{.16f,.24f,.30f,1.f});
        if (value>0.f) renderer_.roundedRect(x,meterY,width*rf::clamp(value),4.f,2.f,color);
    };

    label("DRIVER SKILL",43,labelY,11.5f,accent,Mono);
    float xp=0.f;
    if (profile) {
        const unsigned level=profile->level();
        const unsigned previous=careerExperienceForLevel(level);
        const unsigned next=careerExperienceForLevel(level+1u);
        xp=level==careerMaximumLevel?1.f:float(profile->experience()-previous)/float(next-previous);
        right("LVL "+std::to_string(level)+" / "+std::to_string(careerMaximumLevel),276,labelY,11.f,white,Mono);
    } else right("UNRANKED",276,labelY,11.f,muted,Mono);
    meter(43,233,xp,accent);

    label("CAR CLASS "+std::to_string(rating.raceClass)+" / "+std::to_string(maximumRaceClass),305,
        labelY,11.5f,lime,Mono);
    right(std::to_string(rating.performanceScore)+" PERF",575,labelY,11.5f,white,Mono);
    meter(305,270,performance,lime);

    label("CAR INTEGRITY",603,labelY,11.5f,muted,Mono);
    right(std::to_string(std::lround(100.f*health))+"%",764,labelY,11.5f,condition,Mono);
    meter(603,161,health,condition);

    if (profile) {
        renderer_.rect(778,freeRoamStatusTop+6.f,1,21,rule);
        label("CASH",793,labelY+3.f,11.5f,muted,Mono);
        const auto cash=dollars(profile->funds());
        const float cashSize=std::min(17.f,17.f*127.f/std::max(1.f,measure(cash,17.f,Display)));
        right(cash,972,labelY,cashSize,white,Display);
    }
}

} // namespace relay
