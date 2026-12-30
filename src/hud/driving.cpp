#include "minimap_compass.hpp"
#include "city/port.hpp"
#include "race/ring.hpp"
#include "map_symbols.hpp"
#include "career_access.hpp"
#include "career_workshops.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace relay {

using namespace hud_detail;

namespace hud_detail {

void weatherIcon(gfx::Renderer& renderer,Weather kind,bool day,float x,float y,Color color) {
    const auto stroke=[&](float x1,float y1,float x2,float y2) {
        renderer.line(x+x1,y+y1,x+x2,y+y2,color,1.55f);
    };
    switch (kind) {
    case Weather::Clear:
        if (day) {
            disk(renderer,x,y,3.3f,color);
            constexpr std::array rays{V3{1,0,0},V3{.707f,0,.707f},V3{0,0,1},V3{-.707f,0,.707f},
                V3{-1,0,0},V3{-.707f,0,-.707f},V3{0,0,-1},V3{.707f,0,-.707f}};
            for (const auto ray:rays) stroke(ray.x*5.f,ray.z*5.f,ray.x*7.7f,ray.z*7.7f);
        } else {
            renderer.arc(x,y,6.f,1.024f,2.f*rf::pi-1.024f,1.65f,color,color);
            renderer.arc(x+4.f,y,5.2f,1.741f,2.f*rf::pi-1.741f,1.65f,color,color);
        }
        break;
    case Weather::Overcast:
    case Weather::Showers:
    case Weather::HeavyRain: {
        const bool rain=kind!=Weather::Overcast;
        const float base=y+(rain?-2.8f:1.f);
        disk(renderer,x-4.9f,base,3.3f,color);
        disk(renderer,x-.7f,base-2.5f,4.4f,color);
        disk(renderer,x+4.4f,base,3.8f,color);
        renderer.roundedRect(x-5.f,base,10.f,3.6f,1.3f,color);
        if (rain) {
            stroke(-3.2f,3.1f,-4.7f,6.6f);
            stroke(1.0f,3.1f,-.5f,6.6f);
            if (kind==Weather::HeavyRain) stroke(5.2f,3.1f,3.7f,6.6f);
        }
        break;
    }
    case Weather::SeaFog:
        stroke(-4.7f,-3.9f,6.f,-3.9f);
        stroke(-7.3f,0.f,7.3f,0.f);
        stroke(-5.4f,3.9f,4.6f,3.9f);
        break;
    case Weather::Count:
        break;
    }
}

} // namespace hud_detail

std::optional<Waypoint> Interface::minimapPin(const Race& race,float x,float y) const {
    if (minimapRace_!=&race || !race.freeDrive()) return {};
    float closest=9.f;
    const MinimapPin* found=nullptr;
    for (const auto& pin:minimapPins_) {
        const float gap=rf::flatDistance(pin.badge,{x,0,y});
        if (gap<closest) { closest=gap; found=&pin; }
    }
    if (found) return found->place;
    return {};
}

void Interface::minimapPointer(const Race& race,const UiInput& input,float dt) {
    pointerTime_=input.moved?2.5f:std::max(0.f,pointerTime_-dt);
    if (!race.freeDrive() || !pointerTime_ ||
        std::hypot(input.x-minimapLeft-minimapWidth*.5f,input.y-minimapTop-107.f)>82.f) return;
    // The driving view normally hides the OS cursor. Show a small pointer
    // using the same logical coordinates as the displaced destination icons.
    if (const auto pin=minimapPin(race,input.x,input.y)) {
        const auto caption=std::string(mapWaypointName(*pin))+"   /   FAST TRAVEL";
        const float width=measure(caption,12.f,Display)+24.f;
        renderer_.roundedRect(minimapLeft,pinCaptionTop,width,23.f,6.f,{.013f,.034f,.048f,.67f});
        label(caption,minimapLeft+12.f,pinCaptionTop+5.f,12.f,routeColor,Display);
    }
    disk(renderer_,input.x,input.y,4.2f,{.02f,.03f,.05f,1});
    disk(renderer_,input.x,input.y,2.7f,white);
}

void Interface::driving(const Race& race,const OpenWorld& mapWorld,const VehicleFitment& fitment,CameraView view,bool frontView,bool tournament,unsigned round,CareerCarRating rating,std::string_view message,
                        const Navigation* navigation,std::span<const MapBuilding> buildings,const Career* career,float dt,
                        const EventLeaderboard* records,float interpolation,const DriveReadout* drive) {
    const auto& player=race.racers[0];
    const auto& v=player.vehicle;
    const auto& progress=player.progress;
    const auto* open=race.openWorld();
    const auto& track=trackInfo(race.venue());
    const unsigned carClass=rating.raceClass;
    const bool freeRoam=race.freeDrive() && open;
    constexpr float topInset=drivingStatusHeight;
    const float integrity=v.damage.bodyEngineIntegrity();
    const unsigned driverLevel=career?career->level():careerMaximumLevel;
    constexpr Color backing{.024f,.039f,.051f,.60f}, tier{.047f,.074f,.090f,.62f};
    constexpr Color line{.49f,.65f,.73f,.56f};
    const auto capsule=[&](float x,float y,float w,float h,float r,Color tint) {
        renderer_.roundedRect(x,y,w,h,r,tint);
    };
    const auto dashboard=[&](Rect box,Color accent) {
        capsule(box.x,box.y+3.f,box.w,box.h,12.f,{.008f,.015f,.024f,.12f});
        capsule(box.x,box.y,box.w,box.h,12.f,{accent.r*.42f,accent.g*.52f,accent.b*.58f,.15f});
        capsule(box.x+1.f,box.y+1.f,box.w-2.f,box.h-2.f,11.f,backing);
    };
    const auto meter=[&](float x,float y,float w,float h,float value,Color fill) {
        capsule(x,y,w,h,h*.5f,{.29f,.42f,.48f,.49f});
        if (value>0.f) capsule(x,y,w*rf::clamp(value),h,h*.5f,fill);
    };
    if (v.impactFlash>.10f) {
        for (int i=0;i<10;++i) {
            const float alpha=v.impactFlash*.38f*std::pow(1.f-float(i)/10.f,2.f);
            const Color flash{.81f,.16f,.09f,alpha};
            renderer_.rect(0,float(i)*2.f,1280,2.f,flash);
            renderer_.rect(0,718.f-float(i)*2.f,1280,2.f,flash);
        }
    }
    const bool glance=compactDrivingHud_ && v.speed>3.f && !v.disabled();
    drivingStatus(career,rating,integrity);
    drivingCondition(v,fitment);
    const bool guidance=navigation && navigation->target() && waypointUnlocked(*navigation->target(),carClass,driverLevel);
    const GarageSite* facility=nullptr;
    auto garage=GarageAccess::Away;
    if (race.freeDrive()) for (const auto& site:cityLayout().garages()) {
        if (career && !workshopAccess(&site,true).permits(driverLevel)) continue;
        garage=garageAccess(v,site);
        if (garage!=GarageAccess::Away) { facility=&site; break; }
    }
    std::optional<RaceRing> ring;
    if (freeRoam) ring=raceRing(*open,v.state.position,v.state.velocity,carClass,driverLevel);
    const auto* fuelSite=race.freeDrive()?cityLayout().nearbyFuel(v.state.position):nullptr;
    // Match tick's service priority. A nearby shop or pump is not an interaction
    // until the vehicle is parked. Keep the event card on screen in either case.
    const bool pumpReady=fuelSite && fuelBayReady(v,*fuelSite);
    const bool serviceReady=pumpReady || garage==GarageAccess::Ready;
    const bool showService=!ring || serviceReady;
    const auto toBay=northstar::pitBox-v.state.position;
    const bool pitLane=std::abs(toBay.x)<42.f && toBay.z<3.f && toBay.z>-15.f && std::abs(toBay.y)<3.f;
    const bool prompt=facility || fuelSite || ring || pitLane;
    const float ringY=(guidance?88.f:20.f)+topInset;
    const float promptY=ringY+(ring && serviceReady?78.f:0.f);
    const V3 carForward=rf::transformVector(v.pose(interpolation),{0,0,1});
    RivalIntervals rivals;
    if (guidance) {
        constexpr float width=286.f,x=640.f-width*.5f;
        const float y=19.f+topInset;
        dashboard({x,y,width,58},routeColor);
        const auto& target=*navigation->target();
        const auto name=mapWaypointName(target);
        const float title=std::min(16.f,16.f*(width-70.f)/std::max(1.f,measure(name,16,Display)));
        label(name,x+56.f,y+6.f,title,white,Display);
        if (navigation->arrived()) {
            label("DESTINATION REACHED",x+56.f,y+32.f,11.5f,routeColor,Mono);
            disk(renderer_,x+28.f,y+29.f,8.0f,routeColor);
        } else if (navigation->unavailable()) {
            label("NO ROAD ROUTE",x+56.f,y+32.f,11.5f,routeColor,Mono);
        } else {
            const auto cue=navigation->cue();
            const V3 heading=rf::normalized({carForward.x,0.f,carForward.z});
            const V3 rightward=rf::cross(heading,{0,1,0});
            const bool turnAround=rf::dot(cue.incoming,heading)<-.52f;
            const bool turn=cue.turn && cue.distance<110.f && !turnAround;
            const V3 direction=turn?cue.outgoing:cue.incoming;
            const float angle=std::atan2(rf::dot(direction,rightward),rf::dot(direction,heading));
            const float sine=std::sin(angle),cosine=std::cos(angle);
            const auto arrow=[&](float ax,float ay){return V3{x+28.f+cosine*ax-sine*ay,0,y+29.f+sine*ax+cosine*ay};};
            const auto stroke=[&](V3 a,V3 b){renderer_.line(a.x,a.z,b.x,b.z,routeColor,3.6f);};
            const auto head=arrow(0,-17.f);
            stroke(arrow(0,16.f),head);
            stroke(head,arrow(-10.f,-6.f));
            stroke(head,arrow(10.f,-6.f));
            const bool turning=turn && std::abs(angle)>.24f;
            const std::string_view instruction=turnAround?"TURN AROUND":turning?(angle>0.f?"TURN RIGHT":"TURN LEFT"):"CONTINUE";
            label(instruction,x+56.f,y+32.f,11.5f,routeColor,Mono);
            this->right("DEST.  "+routeDistance(navigation->remaining(),units_),x+width-12.f,y+32.f,11.5f,white,Mono);
        }
    }
    if (race.freeDrive()) {
        if (ring) {
            const auto& event=trackInfo(ring->venue);
            const bool ready=ring->action==RingAction::Ready && !serviceReady;
            dashboard({493,ringY,294,70},event.accent);
            const float size=std::min(19.f,19.f*266.f/std::max(1.f,measure(event.name,21.f,Display)));
            label(event.name,506,ringY+6.f,size,white,Display);
            const auto requirement=eventEntryLabel(ring->venue,career!=nullptr);
            const float entrySize=std::min(10.f,2660.f/std::max(1.f,measure(requirement,10.f,Mono)));
            label(requirement,506,ringY+31.f,entrySize,muted,Mono);
            std::string action;
            switch (ring->action) {
            case RingAction::Ready:
                action=serviceReady?"LEAVE SERVICE BAY TO ENTER":
                    career?"ENTER / A  VIEW EVENT":"ENTER / A  START RACE";
                break;
            case RingAction::SlowDown: action="SLOW DOWN TO ENTER"; break;
            case RingAction::ClassLocked: action="LOCKED  /  YOUR CAR CLASS "+std::to_string(carClass); break;
            case RingAction::LevelLocked: action="LOCKED  /  YOUR LEVEL "+std::to_string(driverLevel); break;
            case RingAction::BothLocked:
                action="LOCKED  /  YOUR LEVEL "+std::to_string(driverLevel)+"  /  CLASS "+std::to_string(carClass);
                break;
            }
            label(action,506,ringY+47.f,12,ready?event.accent:warning,Mono);
        }
    } else {
        constexpr float raceInset=standingsTop-23.f;
        const auto entries=unsigned(race.racers.size());
        if (entries==1u) {
            dashboard({29,23+raceInset,conditionWidth,61},track.accent);
            label(tournament?"CHAMPIONSHIP":"TIME TRIAL",43,29+raceInset,12,track.accent,Mono);
            label(tournament?"Round "+std::to_string(round)+" of "+std::to_string(roundCount):"Solo run",42,48+raceInset,19,white,Display);
        } else {
            const auto order=race.order();
            rivals=race.rivalIntervals(order);
            const auto spot=unsigned(std::find(order.begin(),order.end(),0u)-order.begin());
            dashboard({29,23+raceInset,conditionWidth,75},track.accent);
            label(tournament?"ROUND "+std::to_string(round)+" OF 4":"POSITION",43,28+raceInset,12,track.accent,Mono);
            mono(std::to_string(spot+1),42,37+raceInset,49,white);
            mono("/ "+std::to_string(entries),93,58+raceInset,18,muted);
            const unsigned visible=std::min(entries,4u),start=std::min(entries-visible,spot>1?spot-1:0);
            for (unsigned row=0;row<visible;++row) {
                const unsigned place=start+row,id=order[place];
                const float y=105.f+raceInset+float(row)*23.3f;
                capsule(29,y,conditionWidth,21.3f,7.f,id==0?Color{.095f,.166f,.151f,.71f}:tier);
                mono(std::to_string(place+1),42,y+1,12,id==0?track.accent:muted);
                renderer_.rect(63,y+7,3,8,id==0?track.accent:race.opponent(id).color);
                const auto name=race.opponent(id).name;
                const float allowed=conditionWidth-(74.f-minimapLeft)-(race.racers[id].progress.done()?42.f:12.f);
                const float nameSize=std::min(13.f,13.f*allowed/std::max(1.f,measure(name,13.f,Mono)));
                label(name,74,y+1.f,nameSize,id==0?white:muted,Mono);
                if (race.racers[id].progress.done())
                    right(race.racers[id].progress.retired?"DNF":"FIN",minimapLeft+conditionWidth-14.f,y+2,10,muted,Mono);
            }
            if (!progress.retired) {
                dashboard({29,207+raceInset,conditionWidth,74},track.accent);
                const auto row=[&](std::string_view direction,const std::optional<RivalInterval>& rival,float y) {
                    label(direction,43,y,10,muted,Mono);
                    const auto interval=rival && rival->seconds?decimal(*rival->seconds,2)+" s":"--";
                    const float edge=minimapLeft+conditionWidth-12.f;
                    if (rival) {
                        const auto& opponent=race.opponent(rival->racer);
                        disk(renderer_,46,y+24.f,3.f,opponent.color);
                        const float room=edge-63.f-measure(interval,14.f,Mono);
                        const float size=std::min(12.f,12.f*room/std::max(1.f,measure(opponent.name,12.f,Mono)));
                        label(opponent.name,55,y+14.f,size,white,Mono);
                    }
                    right(interval,edge,y+10.f,14,rival && rival->seconds?white:muted,Mono);
                };
                row("AHEAD",rivals.ahead,211.f+raceInset);
                renderer_.rect(43,244+raceInset,conditionWidth-28.f,1.f,{.32f,.48f,.54f,.31f});
                row("BEHIND",rivals.behind,247.f+raceInset);
            }
        }
        const float y=drivingRightColumnTop;
        constexpr float start=timingLeft+12.f,end=drivingHudRight-12.f,room=end-start;
        dashboard({timingLeft,y,conditionWidth,progress.done()?140.f:160.f},track.accent);
        const auto title=upper(track.name);
        right(title,end,y+5.f,std::min(12.f,12.f*room/std::max(1.f,measure(title,12.f,Mono))),track.accent,Mono);
        const auto elapsed=timeText(progress.finish>0.f?progress.finish:race.elapsed());
        right(elapsed,end,y+21.f,26,white,Mono);
        const auto lap=race.track.closed()?"LAP "+std::to_string(progress.lap(race.track,race.laps()))+" / "+std::to_string(race.laps()):
            upper(track.kind);
        const std::string pb=records && !records->runs.empty()?"PB "+recordTime(records->runs.front().time):"";
        const float lapWidth=room-(pb.empty()?0.f:measure(pb,11.f,Mono)+6.f);
        label(lap,start,y+55.f,std::min(11.f,11.f*lapWidth/std::max(1.f,measure(lap,11.f,Mono))),muted,Mono);
        if (!pb.empty()) right(pb,end,y+55.f,11,muted,Mono);
        const float covered=progress.completion(race.track,race.laps());
        label("RACE PROGRESS",start,y+74.f,11,muted,Mono);
        right(std::to_string(int(covered*100.f))+"%",end,y+72.f,14,white,Mono);
        meter(start,y+92.f,room,5,covered,track.accent);
        label("BEST LAP",start,y+104.f,11,muted,Mono);
        right(progress.best>0.f?timeText(progress.best):records && records->bestLap?recordTime(records->bestLap):"--:--.---",
            end,y+102.f,14,white,Mono);
        if (!progress.done()) {
            const auto guide=race.racingLine().at(progress.projection.s);
            const auto color=racingLineColor(racingLineStress(guide,rf::flatDistance({},v.state.velocity)));
            label("TARGET SPEED",start,y+125.f,11,muted,Mono);
            right(std::to_string(std::lround(units::speed(guide.targetSpeed,units_)))+
                units::speedSuffix(units_),end,y+122.f,15,color,Mono);
        }
        const auto entry=eventEntryLabel(race.venue(),career!=nullptr);
        const float entrySize=std::min(9.3f,9.3f*room/std::max(1.f,measure(entry,9.3f,Mono)));
        label(entry,start,y+(progress.done()?123.f:144.f),entrySize,muted,Mono);
    }
    const bool electric=v.spec().electric;
    if (pitLane && !progress.done() && !ring && race.countdown()<=0.f) {
        const float fraction=race.pitProgress();
        const bool inside=northstar::inPitBox(v.state.position);
        dashboard({475,promptY,330,68},routeColor);
        label("08   PIT SERVICE",490,promptY+6.f,18,white,Display);
        right(inside?"BOX":std::to_string(int(std::round(rf::length(toBay))))+" m",789,promptY+9.f,13,routeColor,Mono);
        const auto text=!inside?"STOP IN THE MARKED BOX":fraction>=1.f?"REPAIRED  /  NEW TIRES  /  GO":
            fraction>0.f?"HOLD  /  "+decimal((1.f-fraction)*Race::serviceSeconds,1)+" s":"STOP TO REPAIR AND CHANGE TIRES";
        label(text,490,promptY+32.f,12,fraction>=1.f?lime:white,Mono);
        meter(490,promptY+53.f,299.f,5.f,fraction,fraction>=1.f?lime:routeColor);
    } else if (showService && fuelSite && (!facility || pumpReady)) {
        dashboard({475,promptY,330,73},lime);
        label(fuelSite->name,488,promptY+7.f,21,white,Display);
        const float room=v.spec().tank-v.fuel;
        const unsigned rate=electric?chargingCentsPerKwh:fuelSite->centsPerLitre;
        const auto price=electric?"$"+decimal(float(rate)*.01f,2)+" / kWh":
            "$"+decimal(units::fuelPrice(rate,units_),2)+units::fuelPriceSuffix(units_);
        std::string activity,detail=price;
        if (pumpReady) {
            const auto offer=quoteFuel(room,rate,career?career->funds():std::numeric_limits<uint64_t>::max());
            if (room<=.025f) activity=electric?"BATTERY FULL":"TANK FULL";
            else if (offer.litres<=0.f) activity=electric?"NOT ENOUGH CASH TO CHARGE":"NOT ENOUGH CASH FOR FUEL";
            else {
                activity=std::string(electric?"ENTER / A  CHARGE  ":"ENTER / A  REFUEL  ")+dollars(offer.cost);
                detail=(electric?decimal(offer.litres)+" kWh":fuelText(offer.litres,units_))+"  /  "+price;
            }
        } else activity=fuelSite->parked(v.state.position)?"STOP ON THE PUMP RING":"STOP ON ANY GLOWING PUMP RING";
        label(activity,490,promptY+33.f,12,lime,Mono);
        label(detail,490,promptY+53.f,11,muted,Mono);
    }
    if (showService && !pumpReady && garage!=GarageAccess::Away) {
        dashboard({475,promptY,330,73},lime);
        const auto name=facility->label();
        const float size=std::min(21.f,21.f*300.f/std::max(1.f,measure(name,21.f,Display)));
        label(name,489,promptY+7.f,size,white,Display);
        const bool workshop=facility->kind==Facility::Tuning || facility->kind==Facility::BodyWorks;
        const auto access=workshopAccess(facility,career!=nullptr);
        const auto enter=facility->kind==Facility::Safehouse?"ENTER / A  OPEN PRIVATE GARAGE":
            facility->dealer()?"ENTER / A  BROWSE CARS":workshop?"ENTER / A  OPEN WORKSHOP":"ENTER / A  CONFIRM";
        if (career && workshop)
            label(upper(access.grade)+"   /   "+upper(upgradeTiers[unsigned(access.highest)])+" KITS",
                490,promptY+31.f,9.5f,muted,Mono);
        label(garage==GarageAccess::Ready?enter:"STOP IN THE MARKED BAY",
            490,promptY+(career && workshop?48.f:41.f),12,lime,Mono);
    }
    if (!glance || race.weather().kind==Weather::HeavyRain || race.weather().kind==Weather::SeaFog ||
        (race.weather().secondsUntilChange>=0.f && race.weather().secondsUntilChange<12.f)) {
        const auto& weather=race.weather();
        const int minutes=weather.minuteOfDay();
        char clock[8];
        std::snprintf(clock,sizeof(clock),"%02d:%02d",minutes/60,minutes%60);
        constexpr float weatherRight=drivingHudRight,weatherWidth=148.f,weatherLeft=weatherRight-weatherWidth;
        constexpr Color weatherText{.91f,.95f,.97f,.96f},forecastText{.80f,.86f,.90f,.93f},
            weatherShadow{.008f,.016f,.025f,.90f};
        const float weatherTop=drivingRightColumnTop+(race.freeDrive()?0.f:172.f);
        const bool forecast=weather.secondsUntilChange>=0.f;
        const bool daylight=minutes>=6*60 && minutes<18*60;
        capsule(weatherLeft,weatherTop,weatherWidth,forecast?40.f:24.f,5.f,{.012f,.026f,.039f,.29f});
        weatherIcon(renderer_,weather.kind,daylight,weatherLeft+15.7f,weatherTop+12.7f,weatherShadow);
        weatherIcon(renderer_,weather.kind,daylight,weatherLeft+15.f,weatherTop+12.f,weatherText);
        const auto weatherLabel=[&](std::string_view value,float x,float y,float size,Color color) {
            label(value,x+.65f,y+1.f,size,weatherShadow,Mono);
            label(value,x,y,size,color,Mono);
        };
        constexpr float weatherContentRight=weatherRight-8.f;
        const auto weatherTime=[&](std::string_view value,float y,float size,Color color) {
            weatherLabel(value,weatherContentRight-measure(value,size,Mono),y,size,color);
        };
        weatherLabel(upper(weatherName(weather.kind)),weatherLeft+29.f,weatherTop+3.f,12.f,weatherText);
        weatherTime(clock,weatherTop+4.f,11.f,forecastText);
        if (forecast) {
            const auto remaining=unsigned(std::ceil(weather.secondsUntilChange));
            char countdown[16];
            std::snprintf(countdown,sizeof(countdown),"%02u:%02u",remaining/60u,remaining%60u);
            weatherLabel("NEXT "+upper(weatherName(weather.nextKind)),weatherLeft+8.f,weatherTop+21.f,10.f,forecastText);
            weatherTime(countdown,weatherTop+20.f,12.f,weatherText);
        }
    }

    constexpr float mx=minimapLeft+minimapWidth*.5f,my=minimapTop+107.f,mr=78.f;
    if (!compactDrivingHud_) dashboard({minimapLeft,minimapTop,minimapWidth,minimapHeight},routeColor);
    else {
        disk(renderer_,mx,my,mr+1.6f,{routeColor.r,routeColor.g,routeColor.b,.18f});
        capsule(minimapLeft+6.f,653.f,minimapWidth-12.f,glance?22.f:36.f,8.f,{.008f,.016f,.020f,.58f});
        if (!glance) capsule(minimapLeft+6.f,475.f,minimapWidth-12.f,21.f,8.f,{.008f,.016f,.020f,.58f});
    }
    disk(renderer_,mx,my,mr,{.024f,.047f,.061f,compactDrivingHud_?.53f:.25f});
    const float zoom=rf::clamp(v.speed/56.f);
    const float targetRange=open?rf::mix(104.f,294.f,zoom*(2.f-zoom)):rf::mix(89.f,205.f,zoom*(2.f-zoom));
    if (minimapRace_!=&race || minimapRange_<=0.f) {
        minimapRange_=targetRange;
        minimapDistrict_.reset();
    }
    minimapRace_=&race;
    minimapRange_=rf::mix(minimapRange_,targetRange,rf::dampingWeight(4.2f,dt));
    const float range=minimapRange_;
    const float scale=mr/range;
    const float s=progress.projection.s;
    const auto forwardPlane=open?carForward:race.track.at(s).tangent;
    const V3 flat=rf::normalized({forwardPlane.x,0,forwardPlane.z});
    const V3 mapForward=rf::dot(flat,flat)>.5f?flat:V3{0,0,1};
    const V3 mapRight=rf::normalized(rf::cross(mapForward,{0,1,0}));
    const V3 playerPosition=rf::mix(v.previous.position,v.state.position,interpolation);
    const V3 center=open?playerPosition+mapForward*(range*.16f):race.track.lane(s+range*.135f,0.f);
    const auto plot=[&](V3 p){ const auto d=p-center; return V3{mx+rf::dot(d,mapRight)*scale,0,my-rf::dot(d,mapForward)*scale}; };
    const auto draw=[&](V3 a,V3 b,Color color,float width) {
        clippedLine(renderer_,a,b,mx,my,mr-3.f-width*.5f,color,width);
    };
    for (const auto& strip:districtStrips()) {
        if (!strip.intersects(center,range,range)) continue;
        const auto& p=strip.points;
        const std::array points{plot(p[0]),plot(p[1]),plot(p[2]),plot(p[3])};
        minimapDeck(renderer_,points,mx,my,mr-3.8f,mapDistricts[strip.district].tint(.095f));
    }
    for (int j=-3;j<=3;++j) {
        const float d=float(j)*19.f;
        const V3 h0{mx-mr,0,my+d},h1{mx+mr,0,my+d};
        const V3 v0{mx+d,0,my-mr},v1{mx+d,0,my+mr};
        const Color grid{.24f,.37f,.47f,.15f};
        clippedLine(renderer_,h0,h1,mx,my,mr-4.f,grid,.64f);
        clippedLine(renderer_,v0,v1,mx,my,mr-4.f,grid,.64f);
    }
    const auto& city=cityLayout();
    if (center.x+range>2580.f && center.z-range<port::coast[0].north) {
        float previousBank=port::coast[0].top;
        for (const auto& r:port::coast) {
            if (r.north<center.z-range) break;
            if (r.south<=center.z+range) {
                const auto north=plot({r.top,0,r.north}),south=plot({r.bottom,0,r.south});
                const std::array bay{north,south,plot({port::westLimit,0,r.south}),plot({port::westLimit,0,r.north})};
                minimapFill(renderer_,bay,mx,my,mr-3.8f,mapWater);
                if (previousBank!=r.top) draw(plot({previousBank,0,r.north}),north,mapShore,1.f);
                draw(north,south,mapShore,1.f);
            }
            previousBank=r.bottom;
        }
    }
    const auto& river=city.river();
    for (std::size_t first=0;first+1<river.size();first+=3) {
        const auto last=std::min(first+3,river.size()-1);
        if (rf::flatDistance(center,river[last].position)>range+65.f) continue;
        const std::array water{plot(city.riverBank(first,-1.f)),plot(city.riverBank(first,1.f)),
            plot(city.riverBank(last,1.f)),plot(city.riverBank(last,-1.f))};
        minimapFill(renderer_,water,mx,my,mr-3.8f,mapWater);
        draw(water[0],water[3],mapShore,1.0f);
        draw(water[1],water[2],mapShore,1.0f);
    }
    if (airport::contains(center,range)) {
        const auto mark=[&](const airport::Rectangle& area,Color color) {
            if (!area.contains(airport::toLocal(center),range)) return;
            auto corners=airport::worldCorners(area);
            for (auto& vertex:corners) vertex=plot(vertex);
            minimapFill(renderer_,corners,mx,my,mr-3.8f,color);
        };
        auto site=airport::worldOutline;
        for (auto& vertex:site) vertex=plot(vertex);
        minimapFill(renderer_,site,mx,my,mr-3.8f,{.15f,.25f,.28f,.53f});
        for (const auto& apron:airport::aprons) mark(apron,{.25f,.40f,.43f,.80f});
        for (const auto& runway:airport::runways) mark(runway.pavement,{.53f,.65f,.73f,.90f});
        for (const auto& way:airport::taxiways) mark(way,{.38f,.51f,.57f,.78f});
    }
    const auto& lake=city.lake();
    std::vector<V3> shore;
    shore.reserve(lake.size());
    for (const auto& point:lake) shore.push_back(plot(point));
    minimapFill(renderer_,shore,mx,my,mr-3.8f,mapWater);
    for (std::size_t i=0;i<shore.size();++i) draw(shore[i],shore[(i+1)%shore.size()],mapShore,1.05f);
    // Keep a padded neighborhood of static footprints so the driving HUD can
    // pan and rotate without scanning the entire city on every frame.
    if (buildings.data()!=minimapBuildingSource_.data() || buildings.size()!=minimapBuildingSource_.size() ||
        range+rf::flatDistance(center,minimapBuildingCenter_)>minimapBuildingRange_) {
        minimapBuildingSource_=buildings;
        minimapBuildingCenter_=center;
        minimapBuildingRange_=range+48.f;
        minimapBuildings_.clear();
        const auto nearby=[&](V3 p,float w,float d) {
            const auto delta=p-center;
            const float limit=minimapBuildingRange_+w+d;
            return delta.x*delta.x+delta.z*delta.z<=limit*limit;
        };
        for (std::size_t i=0;i<buildings.size();++i) {
            const auto& building=buildings[i];
            const auto& wing=building.rearWing;
            if (nearby(building.center,building.halfWidth,building.halfDepth) ||
                (wing && nearby(wing->center,wing->halfWidth,wing->halfDepth))) minimapBuildings_.push_back(i);
        }
    }
    for (const auto index:minimapBuildings_) {
        const auto& building=buildings[index];
        const Color solid=building.landmark?Color{.30f,.274f,.191f,.94f}:Color{.12f,.16f,.183f,.95f};
        const Color edge=building.landmark?Color{.65f,.561f,.332f,.88f}:Color{.24f,.31f,.34f,.87f};
        const auto drawWing=[&](V3 p,float w,float d) {
            if (rf::flatDistance(center,p)>range+w+d) return;
            const V3 x=building.right*w,z=building.front*d;
            const std::array corners{plot(p-x-z),plot(p-x+z),plot(p+x+z),plot(p+x-z)};
            constexpr float interior=(mr-4.f)*(mr-4.f);
            const auto contained=[=](V3 corner) {
                const float x=corner.x-mx,z=corner.z-my;
                return x*x+z*z<=interior;
            };
            if (std::ranges::all_of(corners,contained)) {
                const std::array coordinates{std::array{corners[0].x,corners[0].z},
                    std::array{corners[1].x,corners[1].z},std::array{corners[2].x,corners[2].z},
                    std::array{corners[3].x,corners[3].z}};
                renderer_.convexPolygon(coordinates,solid);
            } else {
                const float thick=2.f*w*scale;
                const unsigned strips=unsigned(std::ceil(thick/1.6f));
                for (unsigned row=0;row<strips;++row) {
                    const float u=(float(row)+.5f)/float(strips);
                    draw(rf::mix(corners[0],corners[3],u),rf::mix(corners[1],corners[2],u),solid,thick/float(strips)+.11f);
                }
            }
            for (unsigned k=0;k<corners.size();++k) draw(corners[k],corners[(k+1)%corners.size()],edge,.87f);
        };
        if (building.rearWing) {
            const auto& wing=*building.rearWing;
            drawWing(wing.center,wing.halfWidth,wing.halfDepth);
        }
        drawWing(building.center,building.halfWidth,building.halfDepth);
    }
    const auto deck=[&](const std::array<V3,4>& quad,Color color) {
        const std::array projected{plot(quad[0]),plot(quad[1]),plot(quad[2]),plot(quad[3])};
        minimapDeck(renderer_,projected,mx,my,mr-3.8f,color);
    };
    // Cache the conservative world-space candidates, never the projected
    // positions. Rotating, zooming and fast travel cannot expose a stale seam.
    if (range+rf::flatDistance(center,minimapRoadCenter_)>minimapRoadRange_) {
        minimapRoadCenter_=center;
        minimapRoadRange_=range+56.f;
        minimapRoads_.clear();
        minimapJunctions_.clear();
        for (const auto& road:city.streets()) {
            const auto a=road.at(0),b=road.at(road.length);
            const float bend=road.circleRadius>0.f?2.f*road.circleRadius:std::abs(road.bow)+3.2f*std::abs(road.meander);
            const float reach=minimapRoadRange_+road.halfWidth+road.sidewalk+bend+8.f;
            const float dx=center.x-std::clamp(center.x,std::min(a.x,b.x),std::max(a.x,b.x));
            const float dz=center.z-std::clamp(center.z,std::min(a.z,b.z),std::max(a.z,b.z));
            if (dx*dx+dz*dz>reach*reach) continue;
            minimapRoads_.push_back(&road);
            for (const auto node:road.junctions) minimapJunctions_.push_back(node);
        }
        std::ranges::sort(minimapJunctions_);
        const auto duplicates=std::ranges::unique(minimapJunctions_);
        minimapJunctions_.erase(duplicates.begin(),duplicates.end());
    }
    const auto& nearby=minimapRoads_;
    // Complete the casing on every arm before filling the intersection.
    // The widest arm owns the rounded join, so side roads never cut a slit.
    for (int layer=0;layer<3;++layer) {
        const auto half=[&](const CityStreet& road) {
            return std::max(road.halfWidth,1.15f/scale)+(layer<2?road.sidewalk:0.f)+(layer==0?1.05f/scale:0.f);
        };
        const auto tint=[&](const CityStreet& road) {
            return layer==0?Color{.052f,.081f,.101f,1}:layer==1?mapFootway:mapRoad(road.kind);
        };
        for (const auto* road:nearby) {
            if (layer==2 && motorwayLink(*road)) continue;
            streetRibbon(*road,half(*road),scale,tint(*road),deck);
        }
        for (auto index:minimapJunctions_) {
            const auto& junction=city.junctions()[index];
            const CityStreet* widest=nullptr;
            for (auto id:junction.streets) {
                const auto& arm=city.streets()[id];
                if (layer==2 && motorwayLink(arm)) continue;
                if (!widest || half(arm)>half(*widest)) widest=&arm;
            }
            if (!widest) continue;
            const auto p=plot(junction.position);
            const float r=half(*widest)*scale,dist=std::hypot(p.x-mx,p.z-my);
            if (dist+r<=mr-3.8f) roadJoin(renderer_,p,r,tint(*widest));
            else if (dist-r<mr-3.8f) mapCircle(junction.position,half(*widest),scale,tint(*widest),deck);
        }
    }
    const auto drawStreet=[&](const CityStreet& street,float start,float end,Color color,float width) {
        traceStreet(street,start,end,[&](float a,float b) { draw(plot(street.at(a)),plot(street.at(b)),color,width); });
    };
    if (range<181.f) for (const auto* street:nearby) {
        const auto lanes=street->lanesPerDirection();
        if (lanes<2 || motorwayLink(*street)) continue;
        const float start=city.junctions()[street->junctions[0]].radius+4.9f;
        const float end=street->length-city.junctions()[street->junctions[1]].radius-4.9f;
        if (start>=end) continue;
        drawStreet(*street,start,end,{.68f,.57f,.32f,.83f},.91f);
        const float around=street->project(center).along;
        const float first=start+11.f*std::max(0.f,std::floor((around-range-start)/11.f));
        for (float d=first;d<std::min(end,around+range);d+=11.f) {
            const auto lineMark=[&](float offset) {
                draw(plot(street->at(d,offset)),plot(street->at(std::min(d+3.6f,end),offset)),{.51f,.62f,.64f,.82f},.68f);
            };
            for (unsigned lane=1;lane<lanes;++lane) {
                const float offset=float(lane)*street->laneWidth();
                lineMark(-offset);
                lineMark(offset);
            }
        }
        for (unsigned side=0;side<2;++side) {
            if (city.junctions()[street->junctions[side]].streets.size()<3 || end-start<5.f) continue;
            const float p=side==0u?start-2.4f:end+2.4f;
            for (float offset=-street->halfWidth+1.1f;offset<street->halfWidth-1.f;offset+=2.4f)
                draw(plot(street->at(p-.84f,offset)),plot(street->at(p+.84f,offset)),{.65f,.75f,.74f,.83f},.97f);
        }
    }
    if (range<350.f) for (const auto& [hub,radius]:city.roundabouts()) {
        if (rf::flatDistance(hub,center)>range+radius) continue;
        mapCircle(hub,radius,scale,{.20f,.43f,.28f,1},deck);
    }
    const V3 extent{range,0.f,range};
    traceHighways(city.highway(),scale,center-extent,center+extent,nearby,deck);
    traceMotorPark(scale,center-extent,center+extent,deck);
    if (!open) {
        const auto& course=race.track;
        const auto& coursePoints=course.points();
        auto courseTint=track.accent;
        courseTint.a=.98f;
        for (std::size_t i=course.closed()?0u:1u,j=course.closed()?coursePoints.size()-1:0u;i<coursePoints.size();j=i++) {
            if (!course.closed() && (coursePoints[i].s<0.f || coursePoints[j].s>course.length())) continue;
            const auto a=coursePoints[j].position-center,b=coursePoints[i].position-center;
            if (std::min(a.x,b.x)>range || std::max(a.x,b.x)<-range ||
                std::min(a.z,b.z)>range || std::max(a.z,b.z)<-range) continue;
            const auto q=plot(coursePoints[i].position);
            draw(plot(coursePoints[j].position),q,courseTint,2.65f);
            if (std::hypot(q.x-mx,q.z-my)<mr-5.2f) roadJoin(renderer_,q,1.325f,courseTint);
        }
    }
    const auto target=race.freeDrive() && guidance?navigation->target():std::optional<Waypoint>{};
    if (target) {
        const auto path=navigation->path();
        const auto routeLine=[&](Color color,float width) {
            for (std::size_t i=1;i<path.size();++i) {
                const auto q=plot(path[i]);
                draw(plot(path[i-1]),q,color,width);
                if (i+1<path.size() && color.a>.9f && std::hypot(q.x-mx,q.z-my)<mr-3.8f-width*.5f)
                    roadJoin(renderer_,q,width*.5f,color);
            }
        };
        routeLine({routeColor.r,routeColor.g,routeColor.b,.26f},6.f);
        routeLine(routeColor,2.7f);
    }

    const V3 radarOrigin{mx,0,my};
    std::array<V3,hud_detail::compass.size()> compassRim{};
    for (std::size_t i=0;i<compassRim.size();++i)
        compassRim[i]=radarOrigin+hud_detail::compass[i].rim(mapRight,mapForward)*(mr-8.5f);
    const auto touchesCompass=[&](V3 p,float radius) {
        return std::any_of(compassRim.begin(),compassRim.end(),[&](V3 letter) {
            const V3 gap=letter-p;
            return rf::dot(gap,gap)<(8.7f+radius)*(8.7f+radius);
        });
    };
    minimapPins_.clear();
    const auto inCircle=[=](V3 p,float inset) { return std::hypot(p.x-mx,p.z-my)<mr-inset; };
    const auto pin=[&](const Waypoint& place,bool active) {
        if (race.freeDrive() && !mapWaypointVisible(place,carClass,driverLevel)) return;
        const auto point=plot(place.position);
        if (!inCircle(point,8.5f)) return;
        constexpr std::array offsets{V3{},V3{0,0,-15},V3{13,0,8},V3{-13,0,8},V3{0,0,17},
            V3{13,0,-13},V3{-13,0,-13}};
        for (const auto offset:offsets) {
            const auto badge=point+offset;
            if (!inCircle(badge,10.5f) || touchesCompass(badge,8.f) ||
                std::any_of(minimapPins_.begin(),minimapPins_.end(),[&](const MinimapPin& prior) {
                    return rf::flatDistance(prior.badge,badge)<14.f;
                })) continue;
            const auto sign=placeSign(place);
            if (rf::flatDistance(badge,point)>2.f)
                draw(point,badge,{sign.color.r,sign.color.g,sign.color.b,.58f},.85f);
            placeBadge(renderer_,badge,sign,.64f,false,active);
            minimapPins_.push_back({badge,place});
            return;
        }
    };
    if (target) pin(*target,true);
    for (const auto& place:mapWorld.waypoints()) {
        if (target && samePlace(place,*target)) continue;
        const bool startingPoint=place.event==race.track.venue();
        if (race.freeDrive() || startingPoint) pin(place,!race.freeDrive() && startingPoint);
    }
    if (!race.freeDrive() && !progress.done()) {
        auto next=plot(race.track.at(race.track.gateDistance(progress.passed)).position);
        if (inCircle(next,7.f)) {
            if (touchesCompass(next,4.5f)) next=radarOrigin+rf::normalized(next-radarOrigin)*(mr-23.f);
            renderer_.rect(next.x-3.f,next.z-3.f,6.f,6.f,white);
            renderer_.rect(next.x-1.8f,next.z-1.8f,3.6f,3.6f,track.accent);
        }
    }
    const auto rivalMarker=[&](unsigned index,bool selected) {
        const auto& racer=race.racers[index];
        const auto& car=racer.vehicle;
        const V3 point=plot(rf::mix(car.previous.position,car.state.position,interpolation));
        auto color=race.opponent(index).color;
        if (racer.progress.retired) color={.62f,.66f,.69f,.70f};
        constexpr Color outline{.016f,.026f,.039f,.97f};
        if (inCircle(point,8.5f)) {
            const auto mark=touchesCompass(point,5.25f)?
                radarOrigin+rf::normalized(point-radarOrigin)*(mr-23.f):point;
            disk(renderer_,mark.x,mark.z,selected?5.25f:3.85f,outline);
            if (selected) disk(renderer_,mark.x,mark.z,4.35f,white);
            disk(renderer_,mark.x,mark.z,selected?3.05f:2.55f,color);
        } else if (selected) {
            const auto heading=rf::normalized(point-V3{mx,0,my});
            const auto tip=radarOrigin+heading*(mr-21.f);
            const auto base=tip-heading*5.f;
            const V3 across{-heading.z*3.8f,0,heading.x*3.8f};
            for (float side:{-1.f,1.f}) {
                const auto wing=base+across*side;
                renderer_.line(wing.x,wing.z,tip.x,tip.z,outline,4.5f);
                renderer_.line(wing.x,wing.z,tip.x,tip.z,color,2.4f);
            }
        }
    };
    for (unsigned i=1;i<race.racers.size();++i)
        if ((!rivals.ahead || rivals.ahead->racer!=i) && (!rivals.behind || rivals.behind->racer!=i))
            rivalMarker(i,false);
    if (rivals.ahead) rivalMarker(rivals.ahead->racer,true);
    if (rivals.behind) rivalMarker(rivals.behind->racer,true);
    const auto trafficSky=race.airTraffic();
    std::array<const airport::Aircraft*,2> contacts{};
    std::array<float,2> distances{1900.f,1900.f};
    for (const auto& flight:trafficSky.planes()) {
        if (!flight.airborne()) continue;
        const float distance=rf::flatDistance(center,flight.position);
        const auto farthest=std::ranges::max_element(distances);
        if (distance>=*farthest) continue;
        contacts[std::size_t(farthest-distances.begin())]=&flight;
        *farthest=distance;
    }
    V3 previousLabel{-1000,0,-1000};
    for (const auto* flight:contacts) {
        if (!flight) continue;
        const auto actual=plot(flight->position);
        const auto offset=actual-radarOrigin;
        const float distance=rf::length(offset);
        const float rim=mr-23.f;
        const V3 screen=radarOrigin+offset*(std::min(1.f,rim/std::max(.01f,distance)));
        if (rf::flatDistance(screen,previousLabel)<23.f) continue;
        previousLabel=screen;
        const Color contact{.57f,.93f,1.f,distance>rim?.71f:1.f};
        airRadarIcon(renderer_,screen,plot(flight->position+flight->heading)-actual,6.f,contact);
        const float width=measure(flight->callsign(),9.f,Mono)+6.f;
        const float tagY=screen.z+(screen.z>my?-19.f:7.f);
        const float span=std::max(0.f,mr-20.f-width*.5f);
        const float tagX=std::clamp(screen.x,mx-span,mx+span);
        renderer_.roundedRect(tagX-width*.5f,tagY,width,12.f,2.5f,{.02f,.06f,.084f,.63f});
        label(flight->callsign(),tagX-width*.5f+3.f,tagY+.13f,9.f,contact,Mono);
    }

    const V3 marker=plot(playerPosition);
    const V3 d=marker-V3{mx,0,my};
    const V3 inside=V3{mx,0,my}+d*(std::min(1.f,(mr-11.f)/std::max(.01f,rf::length(d))));
    const float aim=std::atan2(rf::dot(carForward,mapRight),rf::dot(carForward,mapForward));
    const V3 nose=inside+V3{std::sin(aim)*7.f,0,-std::cos(aim)*7.f};
    const V3 wide{std::cos(aim)*4.3f,0,std::sin(aim)*4.3f};
    const V3 base=inside-(nose-inside)*.35f;
    renderer_.line(base.x+wide.x,base.z+wide.z,nose.x,nose.z,white,1.8f);
    renderer_.line(nose.x,nose.z,base.x-wide.x,base.z-wide.z,white,1.8f);
    renderer_.line(base.x-wide.x,base.z-wide.z,base.x+wide.x,base.z+wide.z,track.accent,1.4f);
    arc(renderer_,mx,my,mr,0.f,2*rf::pi,1.35f,line);
    for (std::size_t i=0;i<compassRim.size();++i) {
        const auto& point=hud_detail::compass[i];
        const auto rim=compassRim[i];
        const bool north=point.label=="N";
        disk(renderer_,rim.x,rim.z,8.7f,{.008f,.022f,.032f,.91f});
        if (north) disk(renderer_,rim.x,rim.z,7.3f,routeColor);
        label(point.label,rim.x-measure(point.label,11.f,Mono)*.5f,rim.z-7.f,11.f,north?ink:white,Mono);
    }
    const auto surface=race.terrain().ground(v.state.position.x,v.state.position.z).material.surface;
    const auto link=open?city.highway().contact(v.state.position):std::nullopt;
    const bool atMotorPark=open && northstar::reserved(playerPosition);
    std::string_view road=track.name;
    if (link) {
        const auto& section=city.highway().sections()[link->section];
        road=(section.mainline() || section.stadiumBranch())?section.name:"Highway";
    } else if (atMotorPark) {
        road=northstar::parkingEdge(playerPosition)<=0.f?"P1 Visitor Parking":
            playerPosition.x>=northstar::origin.x+390.f?"Main Gate":"Paddock";
        for (auto route:northstar::routes) if (northstar::edge(playerPosition,route)<=0.f) {
            road=northstar::routeNames[unsigned(route)];
            break;
        }
    } else if (open) {
        const auto& street=city.streets()[city.nearestRoad(v.state.position).street];
        road=street.rampDirection?"Highway":street.name;
    }
    const auto streetName=upper(road);
    const auto surfaceName=upper(surfaceSpec(surface).name);
    const auto localDistrict=minimapDistrict_.update(playerPosition);
    const auto districtName=atMotorPark?"NORTHSTAR MOTOR PARK":
        open && airport::contains(playerPosition)?"GLASSPORT AIRPORT":localDistrict;
    if (!glance) {
        const float size=std::min(13.f,13.f*(minimapWidth-30.f)/std::max(1.f,measure(districtName,13.f,Mono)));
        const float start=mx-measure(districtName,size,Mono)*.5f+6.f;
        disk(renderer_,start-9.f,486.f,3.3f,minimapDistrict_.current().ink);
        label(districtName,start,478.f,size,white,Mono);
    }
    const float roadSize=std::min(12.f,12.f*(minimapWidth-16.f)/std::max(1.f,measure(streetName,12.f,Mono)));
    label(streetName,mx-measure(streetName,roadSize,Mono)*.5f,656.f,roadSize,white,Mono);
    if (!glance) label(surfaceName,mx-measure(surfaceName,10.f,Mono)*.5f,673.f,10.f,{.65f,.75f,.80f,1},Mono);

    // Keep the same instruments at rest, under throttle and across HUD modes.
    // The outer half-circle is reserved for nitrous. The inner scale reads RPM.
    constexpr float dialX=1127.f,dialY=525.f;
    constexpr float first=146.f*rf::pi/180.f,last=394.f*rf::pi/180.f;
    constexpr Color critical{1.f,.26f,.21f,1},ice{.71f,.89f,.97f,1};
    const bool wrecked=integrity<=0.f,empty=v.fuel<=.001f;
    const float fuel=rf::clamp(v.fuel/std::max(.01f,v.spec().tank));
    const float limit=std::max(1000.f,v.spec().redline);
    const int thousands=int(std::ceil(limit/1000.f));
    const auto angleForRpm=[&](float rpm) {
        return rf::mix(first,last,rf::clamp(rpm/(float(thousands)*1000.f)));
    };
    const float redLine=angleForRpm(limit*.90f),needle=angleForRpm(v.rpm);
    const auto dialArc=[&](float radius,float start,float end,float thickness,Color from,Color to) {
        renderer_.arc(dialX,dialY,radius,start,end,thickness,from,to);
    };
    const auto dialLabel=[&](std::string_view text,float y,float size,Color color,Face face=Regular) {
        label(text,dialX-measure(text,size,face)*.5f,y,size,color,face);
    };
    const auto radial=[&](float at,float inner,float outer,float width,Color color) {
        const float u=std::cos(at),w=std::sin(at);
        renderer_.line(dialX+u*inner,dialY+w*inner,dialX+u*outer,dialY+w*outer,color,width);
    };
    disk(renderer_,dialX,dialY,111.f,{.008f,.019f,.029f,.69f});
    dialArc(108.f,0.f,2.f*rf::pi,1.8f,{.59f,.79f,.89f,.31f},{.59f,.79f,.89f,.31f});
    constexpr Color rail{.26f,.37f,.42f,.83f},redTrack{.64f,.19f,.15f,.80f};
    dialArc(99.f,first,redLine,6.6f,rail,rail);
    dialArc(99.f,redLine,last,6.6f,redTrack,critical);
    dialArc(99.f,first,std::min(redLine,needle),6.6f,ice,white);
    if (needle>redLine) dialArc(99.f,redLine,needle,6.6f,{1.f,.63f,.19f,1},critical);
    const int step=thousands>12?4:thousands>9?2:1;
    const int minor=thousands>12?2:5;
    for (int i=0;i<=thousands*minor;++i) {
        const float at=angleForRpm(float(i)*1000.f/float(minor));
        const int rpm=i/minor;
        const bool major=i%minor==0;
        const auto tint=at<redLine?white:critical;
        radial(at,major?84.f:89.f,93.f,major?1.8f:1.f,major?tint:muted);
        if (major && (rpm%step==0 || rpm==thousands)) {
            const auto number=std::to_string(rpm);
            label(number,dialX+std::cos(at)*73.f-measure(number,12.f,Regular)*.5f,
                dialY+std::sin(at)*73.f-7.5f,12.f,tint);
        }
    }
    radial(needle,80.f,106.f,5.2f,{.025f,.045f,.055f,.85f});
    radial(needle,80.f,106.f,3.2f,needle>redLine?critical:lime);
    const auto revs=std::to_string(std::max(0L,std::lround(v.rpm)));
    dialLabel(revs+" RPM",469.f,12.f,ice,Mono);
    const auto indicatedSpeed=std::to_string(speedDisplay_.sample(v.speed,units_));
    dialLabel(indicatedSpeed,478.f,57.f,white,Display);
    dialLabel(std::string_view(units::speedSuffix(units_)).substr(1),539.f,12.f,ice,Mono);
    const auto gear=gearLabel(v.gear);
    const float gearX=dialX+(v.hasNitrous()?18.f:0.f);
    capsule(gearX-15.f,560.f,30.f,29.f,7.f,{.27f,.38f,.43f,.52f});
    const std::string_view selectedGear=electric && v.gear>0?std::string_view("D"):std::string_view(gear);
    label(selectedGear,gearX-measure(selectedGear,23.f,Display)*.5f,559.f,23.f,needle>redLine?critical:lime,Display);
    if (v.hasNitrous()) {
        right(v.automatic?"AUTO":"MAN",gearX-21.f,567.f,11.f,muted,Mono);
        const float reserve=rf::clamp(v.nitrousKg/v.setup.nitrousCapacity);
        const bool firing=v.nitrousFlow>.025f;
        const Color tip=firing?Color{.81f,1,1,1}:Color{.18f,.95f,1.f,1.f};
        constexpr Color under{.014f,.043f,.067f,.89f},cold{.06f,.46f,1.f,1.f};
        dialArc(117.f,nosStart,nosAngle(1),12.f,under,under);
        dialArc(117.f,nosStart,nosAngle(1),7.f,{.16f,.31f,.42f,1},{.12f,.25f,.31f,1});
        if (reserve>0.f) {
            dialArc(117.f,nosStart,nosAngle(reserve),firing?10.f:7.6f,cold,tip);
            radial(nosAngle(reserve),113.f,121.f,1.6f,white);
        }
        dialLabel("NOS  "+std::to_string(std::lround(reserve*100.f))+"%",599.f,13.f,
                  reserve<.15f?warning:tip,Display);
    } else {
        dialLabel(electric?"ELECTRIC":v.automatic?"AUTOMATIC":"MANUAL",599.f,11.f,muted,Mono);
    }
    const auto owned=career?career->owned(v.model):nullptr;
    const auto detail=wrecked?"WRECKED":empty?(electric?"BATTERY EMPTY":"OUT OF FUEL"):
        fuel<.19f?(electric?"LOW BATTERY":"LOW FUEL"):integrity<.30f?"CRITICAL":
        integrity<.87f?"DAMAGED":owned?"ODO  "+odometer(owned->kilometres,units_):"READY";
    constexpr float fuelX=dialX-conditionWidth*.5f,fuelRight=fuelX+conditionWidth-12.f;
    dashboard({fuelX,650.f,conditionWidth,38.f},fuel<.19f?warning:ice);
    const auto amount=electric?decimal(v.fuel)+" kWh":fuelText(v.fuel,units_);
    const auto contents=std::string(electric?"Battery  ":"Fuel  ")+amount;
    const float available=conditionWidth-30.f-measure(detail,10.5f,Mono);
    label(contents,fuelX+12.f,655.f,std::min(12.f,12.f*available/std::max(1.f,measure(contents,12.f,Regular))),white);
    right(detail,fuelRight,656.f,10.5f,fuel<.19f || integrity<.87f?warning:white,Mono);
    meter(fuelX+12.f,675.f,conditionWidth-24.f,4.f,fuel,fuel<.19f?warning:ice);
    if (!compactDrivingHud_) {
        constexpr float telemetry=telemetryLeft;
        dashboard({telemetry,586.f,telemetryWidth,102.f},track.accent);
        const bool lifting=v.downforce<=-5.f;
        label(lifting?"LIFT":"DOWNFORCE",telemetry+12.f,596.f,10.f,muted,Mono);
        const auto force=decimal(units::force(std::abs(v.downforce),units_),units::imperial(units_)?0:2)+units::forceSuffix(units_);
        right(force,telemetry+telemetryWidth-11.f,594.f,std::min(12.f,12.f*62.f/std::max(1.f,measure(force,12.f,Mono))),lifting?warning:white,Mono);
        label("TIRE GRIP",telemetry+12.f,620.f,10.f,muted,Mono);
        for (unsigned wheel=0;wheel<v.wheels.size();++wheel) {
            const auto& tire=v.wheels[driverWheelOrder[wheel]];
            const float left=telemetry+12.f+float(wheel%2)*62.f,y=641.f+float(wheel/2)*20.f;
            constexpr std::array<std::string_view,4> positions{"FL","FR","RL","RR"};
            label(positions[wheel],left,y+1.f,9.f,muted,Mono);
            const auto fill=tire.hydroplaning>.20f?Color{.36f,.74f,1.f,1}:tire.skid>.30f?warning:track.accent;
            meter(left+17.f,y+5.f,38.f,4.f,tire.grounded?std::max(tire.gripUsed,tire.skid):0.f,fill);
        }
    }
    const int angle=int(std::round(std::abs(v.sideslip)*180.f/rf::pi));
    std::string alert;
    Color alertColor=track.accent;
    if (std::any_of(v.wheels.begin(),v.wheels.end(),[](const Wheel& tire){return tire.hydroplaning>.26f;})) {
        alert="Aquaplaning"; alertColor=routeColor;
    } else if (angle>=8 && v.driftBlend>.20f) alert="Drift  "+std::to_string(angle)+" deg";
    else if (v.stability>.31f) { alert="Stability control"; alertColor=warning; }
    else if (v.hasNitrous() && v.nitrousKg>0.f && v.nitrousFlow>.03f) { alert="NOS active"; alertColor=routeColor; }
    else if (v.hasNitrous() && v.nitrousKg>0.f && v.overdrive>.17f) alert="Overdrive";
    if (!alert.empty()) {
        constexpr float left=telemetryLeft,width=telemetryWidth;
        const float alertY=compactDrivingHud_?621.f:545.f;
        dashboard({left,alertY,width,26.f},alertColor);
        label(alert,left+(width-measure(alert,12.5f,Display))*.5f,alertY+5.f,12.5f,alertColor,Display);
    }
    constexpr std::array<std::string_view,unsigned(CameraView::Count)> cameraNames{
        "Chase","Close chase","Hood","First person","Front bumper","Far chase"};
    if (!glance) right(frontView?"Front view":cameraNames[unsigned(view)],1251.f,695.f,11.f,muted);
    if (drive) {
        // Use the shortcut strip while steering and reset controls are scripted.
        // Values come from the trace sampler. No synchronous GPU queries here.
        constexpr float x=DriveTimeline::x,y=DriveTimeline::y,w=DriveTimeline::width;
        dashboard({x,y,w,42.f},ice);
        char line[112];
        // Separate from the clickable progress strip and the fuel gauge.
        // Screen UI bypasses scene inspection, including wireframe mode.
        if (!drive->stageName.empty()) {
            constexpr float panel=x+w+8.f;
            const auto ink=drive->paused?routeColor:ice;
            dashboard({panel,y,268.f,42.f},ink);
            const auto stamp=static_cast<unsigned long long>(std::llround(drive->simulationSeconds*1000.));
            std::snprintf(line,sizeof(line),"%u/9  %.*s",drive->stage,
                          int(drive->stageName.size()),drive->stageName.data());
            mono(line,panel+10.f,y+3.f,10.5f,white);
            if (drive->layerToast) {
                // In free roam the standings slot under car condition is empty.
                constexpr float left=29.f,top=standingsTop;
                dashboard({left,top,conditionWidth,48.f},ice);
                mono("RENDER LAYER",left+11.f,top+6.f,11.f,ice);
                right(std::to_string(drive->stage)+" / 9",left+conditionWidth-11.f,top+5.f,12.f,ice,Mono);
                label(drive->stageName,left+11.f,top+21.f,16.f,white,Display);
            }
            std::snprintf(line,sizeof(line),"%02llu:%02llu.%03llu",stamp/60000,stamp/1000%60,stamp%1000);
            right(line,panel+258.f,y+3.f,10.5f,ink,Mono);
            mono(drive->paused?"PAUSED  LEFT/RIGHT 10ms":"SPACE  PAUSE",panel+10.f,y+21.f,10.f,ink);
            right(", / .  LAYER",panel+258.f,y+21.f,10.f,muted,Mono);
        }
        const unsigned elapsed=unsigned(drive->wallSeconds);
        std::snprintf(line,sizeof(line),"%.*s   /   %.*s   %3.0f%%   %02u:%02u",
            int(drive->preset.size()),drive->preset.data(),int(drive->sector.size()),drive->sector.data(),
            double(100.f*rf::clamp(drive->progress)),elapsed/60u,elapsed%60u);
        if (drive->preview)
            std::snprintf(line,sizeof(line),"CLICK TO JUMP    %5.1f%%    %.*s",100.*double(*drive->preview),
                int(drive->previewSector.size()),drive->previewSector.data());
        mono(line,x+12.f,y+3.f,11.5f,drive->preview?routeColor:white);
        right("ESC  STOP",x+w-12.f,y+3.f,10.5f,ice,Mono);
        const auto reading=[&](float offset,const char* name,std::optional<double> value,bool memory) {
            char text[48];
            if (value) std::snprintf(text,sizeof(text),memory?"%s %.1f GiB":"%s %.0f%%",
                                     name,memory?*value/1024.:*value);
            else std::snprintf(text,sizeof(text),"%s --",name);
            mono(text,x+offset,y+18.f,10.5f,muted);
        };
        reading(12.f,"CPU",drive->usage.cpuPercent,false);
        reading(119.f,"GPU",drive->usage.gpuPercent,false);
        reading(218.f,"RAM",drive->usage.ramUsedMiB,true);
        reading(343.f,"VRAM",drive->usage.vramUsedMiB,true);
        constexpr float left=DriveTimeline::left,span=DriveTimeline::span,cy=DriveTimeline::center;
        const float h=drive->preview?4.f:2.6f;
        meter(left,cy-h*.5f,span,h,drive->progress,ice);
        disk(renderer_,left+span*rf::clamp(drive->progress),cy,3.f,ice);
        if (drive->preview) {
            const float cursor=left+span*(*drive->preview);
            disk(renderer_,cursor,cy,5.f,backing);
            disk(renderer_,cursor,cy,3.8f,routeColor);
        }
    } else if (!glance && !progress.done() && race.countdown()<=0.f) {
        dashboard({241.f,656.f,112.f,30.f},track.accent);
        label("R",252.f,662.f,13.f,track.accent,Mono);
        label("Reset car",273.f,662.f,12.f,white);
        if (race.freeDrive()) {
            dashboard({573.f,656.f,116.f,30.f},track.accent);
            label("O",583.f,662.f,13.f,track.accent,Mono);
            label("Service car",602.f,662.f,12.f,white);
        }
        dashboard({361.f,656.f,87.f,30.f},routeColor);
        label("M",371.f,662.f,13.f,routeColor,Mono);
        label("Map",392.f,662.f,12.f,white);
        dashboard({456.f,656.f,109.f,30.f},race.carLights?track.accent:muted);
        label("L",466.f,662.f,13.f,race.carLights?track.accent:muted,Mono);
        label(race.carLights?"Lights auto":"Lights off",484.f,662.f,12.f,white);
    }

    std::string notification;
    bool lapNotice=false;
    if (race.freeDrive() && v.disabled()) notification="O  TO SERVICE CAR";
    else if (progress.retired) notification=v.fuel<=.001f?(electric?"BATTERY EMPTY":"OUT OF FUEL"):"RETIRED";
    else if (progress.finish>0) notification="RACE COMPLETE";
    else if (!open && race.countdown()==0.f && race.elapsed()>1.1f) {
        const auto corner=race.track.at(s);
        const float gate=race.track.gateDistance(progress.passed);
        const float difference=race.track.gap(race.track.wrap(gate),s);
        if (progress.projection.distance>race.track.edgeOffset()+.6f)
            notification="OFF COURSE  /  R TO RECOVER";
        else if (!race.freeDrive() && rf::dot(carForward,corner.tangent)<-.28f && v.speed>3.f)
            notification="WRONG WAY";
        else if (!race.freeDrive() && difference>13.f && difference<62.f)
            notification="MISSED CHECKPOINT  /  R TO RECOVER";
        else if (rf::transformVector(v.pose(1.f),{0,1,0}).y<.39f)
            notification="R TO RECOVER";
        else if (!race.freeDrive() && progress.lastLap>0.f && race.elapsed()-progress.lapStart<2.65f) {
            lapNotice=true;
            notification="LAP "+std::to_string(progress.lap(race.track,race.laps())-1)+"  /  "+timeText(progress.lastLap);
        }
    }
    if (!message.empty()) { notification=message; lapNotice=true; }
    if (!notification.empty()) {
        const Color color=progress.finish>0 || lapNotice?track.accent:warning;
        const float y=prompt?promptY+83.f:(guidance?101.f:37.f)+topInset;
        const float size=std::min(15.f,15.f*334.f/std::max(1.f,measure(notification,15,Mono)));
        const float width=measure(notification,size,Mono);
        const float panel=std::max(176.f,width+32.f);
        dashboard({640.f-panel*.5f,y,panel,39},color);
        label(notification,640.f-width*.5f,y+9.f,size,color,Mono);
        if (progress.done()) {
            const std::string_view next="ENTER TO SHOW RESULTS";
            label(next,640.f-measure(next,13,Mono)*.5f,y+58.f,13,white,Mono);
        }
    } else if (!open && !guidance && !prompt && race.countdown()<=0.f) {
        const bool reverse=race.freeDrive() && rf::dot(carForward,mapForward)<0.f;
        if (const auto next=race.track.nextTurn(s,125.f,reverse)) {
            const float direction=next->curvature>0?-1.f:1.f;
            const bool tight=std::abs(next->curvature)>.032f;
            const auto accent=next->distance<35.f && tight?warning:track.accent;
            dashboard({538,23+topInset,204,48},accent);
            renderer_.line(572,60+topInset,572,47+topInset,accent,2.9f);
            renderer_.line(572,47+topInset,572+direction*15,40+topInset,accent,2.9f);
            renderer_.line(572+direction*15,40+topInset,572+direction*7,38+topInset,accent,2.9f);
            renderer_.line(572+direction*15,40+topInset,572+direction*12,49+topInset,accent,2.9f);
            const std::string arrow=(tight?"TIGHT ":"")+std::string(direction<0?"LEFT":"RIGHT");
            label(arrow,602,28+topInset,13,accent,Mono);
            label(next->distance<=5.f?"NOW":routeDistance(next->distance,units_),602,45+topInset,13,white,Mono);
        }
    }
    if (!race.freeDrive() && (race.countdown()>.0f || race.elapsed()<.81f)) {
        const bool go=race.countdown()<=0;
        const auto countdown=go?std::string("GO"):std::to_string(std::clamp(int(std::ceil(race.countdown())),1,3));
        dashboard({550,129+topInset,180,122},go?track.accent:warning);
        const std::string_view text=go?"GREEN FLAG":"STARTING GRID";
        label(text,640.f-measure(text,13,Mono)*.5f,144+topInset,13,track.accent,Mono);
        label(countdown,640.f-measure(countdown,76,Display)*.5f,164+topInset,76,go?track.accent:white,Display);
    }
}

} // namespace relay
