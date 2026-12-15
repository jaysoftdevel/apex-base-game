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
    const bool classCapped=rating.raceClass>=rating.classLimit;
    const unsigned classFloor=(rating.raceClass-1u)*ratingPointsPerClass;
    const float performance=classCapped?1.f:float(rating.performanceScore-classFloor)/float(ratingPointsPerClass);
    const float health=rf::clamp(integrity);
    const Color condition=health<.25f?warning:health<.65f?Color{.99f,.69f,.31f,1.f}:Color{.55f,.89f,.73f,1.f};
    unsigned finishes=0,podiums=0;
    for (unsigned i=0;i<performanceClassCount;++i) {
        const auto& record=profile.record(PerformanceClass(i));
        finishes+=record.finishes;
        podiums+=record.podiums;
    }

    renderer_.roundedRect(29,3,1222,40,6.f,{.018f,.031f,.043f,.97f});
    renderer_.roundedRect(39,8,3,30,1.5f,driver.accent);
    for (const float x:{269.f,538.f,726.f,1005.f}) renderer_.rect(x,9,1,28,rule);
    const auto meter=[&](float x,float width,float value,Color color) {
        renderer_.roundedRect(x,31.f,width,5.f,2.5f,{.16f,.24f,.30f,1.f});
        if (value>0.f) renderer_.roundedRect(x,31.f,width*rf::clamp(value),5.f,2.5f,color);
    };
    label(driver.name,51,6,18,white,Display);
    label(std::to_string(finishes)+" FINISHES   "+std::to_string(podiums)+" PODIUMS",51,26,10.5f,muted,Mono);
    label("DRIVER LEVEL "+std::to_string(level)+" / "+std::to_string(careerMaximumLevel),285,10,12,driver.accent,Mono);
    right(std::to_string(profile.experience())+" XP",523,10,11.5f,white,Mono);
    meter(285,238,xp,driver.accent);

    label("CASH",553,13,11.5f,muted,Mono);
    const auto cash=dollars(profile.funds());
    const float cashSize=std::min(19.f,19.f*113.f/std::max(1.f,measure(cash,19.f,Display)));
    right(cash,711,10,cashSize,white,Display);

    label("CAR CLASS "+std::to_string(rating.raceClass)+" / "+std::to_string(maximumRaceClass),742,10,12,lime,Mono);
    right(std::to_string(rating.performanceScore)+" PERF",989,10,11.5f,white,Mono);
    meter(742,247,performance,lime);

    label("CAR INTEGRITY",1021,10,12,muted,Mono);
    right(std::to_string(std::lround(100.f*health))+"%",1234,8,15,condition,Mono);
    meter(1021,213,health,condition);
}

} // namespace relay
