#include "map_symbols.hpp"
#include "vehicle/tire_wear.hpp"

#include <cmath>

namespace relay {

using namespace hud_detail;

void Interface::drivingCondition(const Vehicle& car,const VehicleFitment& fitment) {
    constexpr float x=minimapLeft,y=conditionTop,w=conditionWidth;
    constexpr float textX=x+74.f,edge=x+w-11.f;
    const auto& d=car.damage;
    const auto& spec=car.spec();
    renderer_.roundedRect(x,y,w,conditionHeight,11.f,{.012f,.026f,.039f,.73f});
    renderer_.rect(x+64.f,y+10.f,1.f,conditionHeight-20.f,{.52f,.71f,.79f,.24f});
    if (diagram_.model!=car.model || !diagramAtlas_.value) {
        const auto mask=diagram_.trace(car.model,fitment);
        constexpr int size=VehicleDiagram::edge;
        if (!diagramAtlas_.value) diagramAtlas_=renderer_.createUiAtlas(size,size);
        renderer_.uploadUiRegion(diagramAtlas_,0,0,size,size,mask);
    }
    for (const auto& stroke:diagram_.strokes) {
        const bool wheel=stroke.part>=CrashPart::LeftFrontWheel && stroke.part<CrashPart::Count;
        if (wheel && d.missing(stroke.part)!=stroke.detachedOnly) continue;
        constexpr float zoom=(conditionHeight-18.f)/100.f;
        renderer_.imageRegion(diagramAtlas_,x+32.f+stroke.x*zoom,y+conditionHeight*.5f+stroke.y*zoom,
                              stroke.w*zoom,stroke.h*zoom,
                              stroke.uv,damageInk(stroke.damage(d)));
    }
    const auto pct=[](float fraction) { return std::to_string(std::lround(100.f*rf::clamp(fraction)))+"%"; };
    const auto name=spec.selectorName.empty()?spec.name:spec.selectorName;
    const float titleSize=std::min(14.f,14.f*(edge-textX)/std::max(1.f,measure(name,14.f,Display)));
    label(name,textX,y+5.f,titleSize,white,Display);
    const auto metric=[&](float top,std::string_view caption,float harm) {
        label(caption,textX,y+top,13.f,{.78f,.84f,.87f,1});
        right(pct(1.f-harm),edge,y+top,13.f,damageInk(harm));
    };
    metric(23,"Body",d.body);
    metric(39,spec.electric?"Motors":"Engine",d.engine);
    metric(55,"Alignment",std::abs(d.alignment));
    const float left=tread::remaining(d);
    const auto tire=tread::color(left);
    const auto state=left>=.85f?"New":left>=.5f?"Good":left>=.18f?"Used":"Wasted";
    label("Tires",textX,y+74.f,12.5f,white);
    label(state,textX+34.f,y+74.f,12.5f,tire);
    right(pct(left),edge,y+74.f,12.5f,white);
    renderer_.roundedRect(textX,y+94.f,edge-textX,5.f,2.5f,{.25f,.36f,.42f,.55f});
    if (left>0.f) renderer_.roundedRect(textX,y+94.f,(edge-textX)*left,5.f,2.5f,tire);
}

void Interface::drivingStatus(const Career* profile,CareerCarRating rating,float integrity) {
    const auto accent=profile?careerProfile(profile->character()).accent:muted;
    const bool classCapped=rating.raceClass>=rating.classLimit;
    const unsigned classFloor=(rating.raceClass-1u)*ratingPointsPerClass;
    const float performance=classCapped?1.f:float(rating.performanceScore-classFloor)/float(ratingPointsPerClass);
    const float health=rf::clamp(integrity);
    const Color condition=health<.25f?warning:health<.65f?Color{.99f,.69f,.31f,1.f}:Color{.55f,.89f,.73f,1.f};
    constexpr float labelY=4.f,meterY=23.f;
    constexpr Color mint{.56f,.95f,.77f,1.f};
    // This is the only full-width HUD surface. Cover both top corners, even in compact mode.
    renderer_.rect(0,0,1280,drivingStatusHeight,{.018f,.031f,.043f,.95f});
    constexpr float inset=38.f,slot=320.f,span=slot-2.f*inset;
    const auto left=[](unsigned index){return index*slot+inset;};
    const auto edge=[&](unsigned index){return left(index)+span;};
    renderer_.rect(3*slot,0,slot,drivingStatusHeight,{.05f,.23f,.18f,.33f});
    for (unsigned i=1;i<4;++i) renderer_.rect(slot*i,6,1,drivingStatusHeight-12,rule);
    renderer_.rect(0,drivingStatusHeight-1.f,1280,1,rule);
    const auto meter=[&](unsigned index,float value,Color color) {
        renderer_.roundedRect(left(index),meterY,span,3.f,1.5f,{.16f,.24f,.30f,1.f});
        if (value>0.f) renderer_.roundedRect(left(index),meterY,span*rf::clamp(value),3.f,1.5f,color);
    };

    label("DRIVER SKILL",left(0),labelY,12.5f,accent,Mono);
    float xp=0.f;
    if (profile) {
        const unsigned level=profile->level();
        const unsigned previous=careerExperienceForLevel(level);
        const unsigned next=careerExperienceForLevel(level+1u);
        xp=level==careerMaximumLevel?1.f:float(profile->experience()-previous)/float(next-previous);
        right("LVL "+std::to_string(level)+" / "+std::to_string(careerMaximumLevel),edge(0),labelY,12.5f,white,Mono);
    } else right("UNRANKED",edge(0),labelY,12.5f,muted,Mono);
    meter(0,xp,accent);

    label("CAR CLASS "+std::to_string(rating.raceClass)+" / "+std::to_string(maximumRaceClass),left(1),
        labelY,12.5f,lime,Mono);
    right(std::to_string(rating.performanceScore)+" PERF",edge(1),labelY,12.5f,white,Mono);
    meter(1,performance,lime);

    label("CAR INTEGRITY",left(2),labelY,12.5f,muted,Mono);
    right(std::to_string(std::lround(100.f*health))+"%",edge(2),labelY,12.5f,condition,Mono);
    meter(2,health,condition);

    label("CASH",left(3),8,12.5f,mint,Mono);
    const auto cash=profile?dollars(profile->funds()):std::string("UNLIMITED");
    constexpr float maxSize=18.f;
    const float cashSize=maxSize*std::min(1.f,(span-51.f)/std::max(1.f,measure(cash,maxSize,Display)));
    right(cash,edge(3),5.f+(maxSize-cashSize)*.5f,cashSize,white,Display);
}

} // namespace relay
