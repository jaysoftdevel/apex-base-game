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

void Interface::driving(const Race& race,const OpenWorld& mapWorld,CameraView view,bool frontView,bool tournament,unsigned round,CareerCarRating rating,std::string_view message,
                        const Navigation* navigation,std::span<const MapBuilding> buildings,const Career* career,float dt,
                        const EventLeaderboard* records,float interpolation) {
    const auto& player=race.racers[0];
    const auto& v=player.vehicle;
    const auto& progress=player.progress;
    const auto* open=race.openWorld();
    const auto& track=trackInfo(race.venue());
    const unsigned carClass=rating.raceClass;
    const bool freeRoam=race.freeDrive() && open;
    const float topInset=freeRoam?freeRoamStatusTop+freeRoamStatusHeight+4.f:0.f;
    const float integrity=v.condition();
    const unsigned driverLevel=career?career->level():careerMaximumLevel;
    constexpr Color backing{.024f,.039f,.051f,.91f}, tier{.047f,.074f,.090f,.83f};
    constexpr Color line{.49f,.65f,.73f,.56f};
    const auto capsule=[&](float x,float y,float w,float h,float r,Color tint) {
        renderer_.roundedRect(x,y,w,h,r,tint);
    };
    const auto dashboard=[&](Rect box,Color accent) {
        capsule(box.x,box.y+3.f,box.w,box.h,12.f,{.008f,.015f,.024f,.38f});
        capsule(box.x,box.y,box.w,box.h,12.f,{accent.r*.42f,accent.g*.52f,accent.b*.58f,.62f});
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
    if (freeRoam && !glance) freeRoamStatus(career,rating,integrity);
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
    const bool prompt=facility || fuelSite || ring;
    const float ringY=(guidance?101.f:27.f)+topInset;
    const float promptY=ringY+(ring && serviceReady?84.f:0.f);
    const V3 carForward=rf::transformVector(v.pose(interpolation),{0,0,1});
    RivalIntervals rivals;
    if (guidance) {
        constexpr float x=471.f;
        const float y=19.f+topInset;
        dashboard({x,y,338,68},routeColor);
        const auto& target=*navigation->target();
        label(mapWaypointName(target),x+69.f,y+7.f,17,white,Display);
        if (navigation->arrived()) {
            label("DESTINATION REACHED",x+69.f,y+39.f,12,routeColor,Mono);
            disk(renderer_,x+34.f,y+34.f,8.0f,routeColor);
        } else if (navigation->unavailable()) {
            label("NO ROAD ROUTE",x+69.f,y+39.f,12,routeColor,Mono);
        } else {
            const auto cue=navigation->cue();
            const V3 heading=rf::normalized({carForward.x,0.f,carForward.z});
            const V3 rightward=rf::cross(heading,{0,1,0});
            const bool turnAround=rf::dot(cue.incoming,heading)<-.52f;
            const bool turn=cue.turn && cue.distance<110.f && !turnAround;
            const V3 direction=turn?cue.outgoing:cue.incoming;
            const float angle=std::atan2(rf::dot(direction,rightward),rf::dot(direction,heading));
            const float sine=std::sin(angle),cosine=std::cos(angle);
            const auto arrow=[&](float ax,float ay){return V3{x+34.f+cosine*ax-sine*ay,0,y+33.f+sine*ax+cosine*ay};};
            const auto stroke=[&](V3 a,V3 b){renderer_.line(a.x,a.z,b.x,b.z,routeColor,3.6f);};
            const auto head=arrow(0,-17.f);
            stroke(arrow(0,16.f),head);
            stroke(head,arrow(-10.f,-6.f));
            stroke(head,arrow(10.f,-6.f));
            const bool turning=turn && std::abs(angle)>.24f;
            const std::string_view instruction=turnAround?"TURN AROUND":turning?(angle>0.f?"TURN RIGHT":"TURN LEFT"):"CONTINUE";
            label(instruction,x+69.f,y+39.f,12,routeColor,Mono);
            this->right("TO DEST.  "+routeDistance(navigation->remaining(),units_),x+321.f,y+39.f,12,white,Mono);
        }
    }
    if (race.freeDrive()) {
        if (ring) {
            const auto& event=trackInfo(ring->venue);
            const bool ready=ring->action==RingAction::Ready && !serviceReady;
            dashboard({463,ringY,352,78},event.accent);
            const float size=std::min(21.f,21.f*322.f/std::max(1.f,measure(event.name,21.f,Display)));
            label(event.name,476,ringY+6.f,size,white,Display);
            label(eventEntryLabel(ring->venue,career!=nullptr),477,ringY+35.f,10,muted,Mono);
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
            label(action,477,ringY+52.f,12,ready?event.accent:warning,Mono);
        }
    } else {
        const auto entries=unsigned(race.racers.size());
        if (entries==1u) {
            dashboard({29,23+topInset,208,61},track.accent);
            label(tournament?"CHAMPIONSHIP":"TIME TRIAL",43,29+topInset,12,track.accent,Mono);
            label(tournament?"Round "+std::to_string(round)+" of "+std::to_string(roundCount):"Solo run",42,48+topInset,19,white,Display);
        } else {
            const auto order=race.order();
            rivals=race.rivalIntervals(order);
            const auto spot=unsigned(std::find(order.begin(),order.end(),0u)-order.begin());
            dashboard({29,23+topInset,208,75},track.accent);
            label(tournament?"ROUND "+std::to_string(round)+" OF 4":"POSITION",43,28+topInset,12,track.accent,Mono);
            mono(std::to_string(spot+1),42,37+topInset,49,white);
            mono("/ "+std::to_string(entries),93,58+topInset,18,muted);
            const unsigned visible=std::min(entries,4u),start=std::min(entries-visible,spot>1?spot-1:0);
            for (unsigned row=0;row<visible;++row) {
                const unsigned place=start+row,id=order[place];
                const float y=105.f+topInset+float(row)*23.3f;
                capsule(29,y,208,21.3f,7.f,id==0?Color{.095f,.166f,.151f,.95f}:tier);
                mono(std::to_string(place+1),42,y+1,12,id==0?track.accent:muted);
                renderer_.rect(63,y+7,3,8,id==0?track.accent:race.opponent(id).color);
                label(driverName(id),74,y,13,id==0?white:muted,Mono);
                if (race.racers[id].progress.done())
                    right(race.racers[id].progress.retired?"DNF":"FIN",223,y+2,10,muted,Mono);
            }
            if (!progress.retired) {
                dashboard({29,207+topInset,208,74},track.accent);
                const auto row=[&](std::string_view direction,const std::optional<RivalInterval>& rival,float y) {
                    label(direction,43,y,10,muted,Mono);
                    if (rival) {
                        const auto& opponent=race.opponent(rival->racer);
                        disk(renderer_,46,y+24.f,3.f,opponent.color);
                        label(opponent.name,55,y+14.f,12,white,Mono);
                    }
                    std::string interval="--";
                    if (rival && rival->seconds) interval=decimal(*rival->seconds,2)+" s";
                    right(interval,224,y+10.f,15,rival && rival->seconds?white:muted,Mono);
                };
                row("AHEAD",rivals.ahead,211.f+topInset);
                renderer_.rect(43,244+topInset,181,1.f,{.32f,.48f,.54f,.31f});
                row("BEHIND",rivals.behind,247.f+topInset);
            }
        }
        const float y=drivingRightColumnTop;
        dashboard({1002,y,249,progress.done()?143.f:164.f},track.accent);
        right(upper(track.name),1236,y+5.f,12,track.accent,Mono);
        const auto elapsed=timeText(progress.finish>0.f?progress.finish:race.elapsed());
        mono(elapsed,1238-measure(elapsed,27,Mono),y+22.f,27,white);
        const auto lap=race.track.closed()?"LAP "+std::to_string(progress.lap(race.track,race.laps()))+" / "+std::to_string(race.laps()):
            upper(track.kind);
        label(lap,1016,y+58.f,12,muted,Mono);
        if (records && !records->runs.empty())
            right("PB "+recordTime(records->runs.front().time),1237,y+58.f,12,muted,Mono);
        const float covered=progress.completion(race.track,race.laps());
        label("RACE PROGRESS",1016,y+78.f,11,muted,Mono);
        right(std::to_string(int(covered*100.f))+"%",1237,y+76.f,14,white,Mono);
        meter(1015,y+96.f,222,5,covered,track.accent);
        label("BEST LAP",1016,y+113.f,11,muted,Mono);
        right(progress.best>0.f?timeText(progress.best):records && records->bestLap?recordTime(records->bestLap):"–",
            1237,y+110.f,14,white,Mono);
        if (!progress.done()) {
            const auto guide=race.racingLine().at(progress.projection.s);
            const auto color=racingLineColor(racingLineStress(guide,rf::flatDistance({},v.state.velocity)));
            label("TARGET SPEED",1016,y+132.f,11,muted,Mono);
            right(std::to_string(std::lround(units::speed(guide.targetSpeed,units_)))+
                units::speedSuffix(units_),1237,y+128.f,15,color,Mono);
        }
        label(eventEntryLabel(race.venue(),career!=nullptr),1016,y+(progress.done()?130.f:151.f),9.3f,muted,Mono);
    }
    const bool electric=v.spec().electric;
    if (showService && fuelSite && (!facility || pumpReady)) {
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
        constexpr float weatherRight=drivingHudRight,weatherWidth=160.f,weatherLeft=weatherRight-weatherWidth;
        constexpr Color weatherText{.91f,.95f,.97f,.96f},forecastText{.80f,.86f,.90f,.93f},
            weatherShadow{.008f,.016f,.025f,.90f};
        const float weatherTop=drivingRightColumnTop+(race.freeDrive()?0.f:167.f);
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
            weatherLabel("NEXT "+upper(weatherName(weather.nextKind)),weatherLeft+8.f,weatherTop+21.f,10.5f,forecastText);
            weatherTime(countdown,weatherTop+20.f,12.f,weatherText);
        }
    }

    constexpr float mx=minimapLeft+minimapWidth*.5f,my=minimapTop+107.f,mr=78.f;
    if (!compactDrivingHud_) dashboard({minimapLeft,minimapTop,minimapWidth,minimapHeight},routeColor);
    else {
        disk(renderer_,mx,my,mr+1.6f,{routeColor.r,routeColor.g,routeColor.b,.44f});
        capsule(minimapLeft+6.f,653.f,minimapWidth-12.f,glance?22.f:36.f,8.f,{.008f,.016f,.020f,.71f});
        if (!glance) capsule(minimapLeft+6.f,475.f,minimapWidth-12.f,21.f,8.f,{.008f,.016f,.020f,.71f});
    }
    disk(renderer_,mx,my,mr,{.024f,.047f,.061f,compactDrivingHud_?.76f:.97f});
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
    for (int j=-3;j<=3;++j) {
        const float d=float(j)*19.f;
        const V3 h0{mx-mr,0,my+d},h1{mx+mr,0,my+d};
        const V3 v0{mx+d,0,my-mr},v1{mx+d,0,my+mr};
        const Color grid{.24f,.37f,.47f,.15f};
        clippedLine(renderer_,h0,h1,mx,my,mr-4.f,grid,.64f);
        clippedLine(renderer_,v0,v1,mx,my,mr-4.f,grid,.64f);
    }
    const auto& city=cityLayout();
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
    std::vector<const CityStreet*> nearby;
    nearby.reserve(41);
    const auto drawStreet=[&](const CityStreet& street,float start,float end,Color color,float width) {
        traceStreet(street,start,end,[&](float a,float b) { draw(plot(street.at(a)),plot(street.at(b)),color,width); });
    };
    for (const auto& street:city.streets()) {
        const auto b=street.at(street.length);
        const float reach=range+street.halfWidth+street.sidewalk+std::abs(street.bow)+std::abs(street.meander);
        if (std::min(street.start.x,b.x)>center.x+reach || std::max(street.start.x,b.x)<center.x-reach ||
            std::min(street.start.z,b.z)>center.z+reach || std::max(street.start.z,b.z)<center.z-reach)
            continue;
        nearby.push_back(&street);
        const float width=2.f*(street.halfWidth+street.sidewalk)*scale;
        const auto footway=mapFootway;
        drawStreet(street,0.f,street.length,{.068f,.095f,.112f,1},width+2.4f);
        drawStreet(street,0.f,street.length,footway,width);
    }
    for (const auto* street:nearby) {
        if (motorwayLink(*street)) continue;
        drawStreet(*street,0.f,street->length,mapRoad(street->kind),2.f*street->halfWidth*scale);
    }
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
        const auto p=plot(hub);
        const float width=std::max(2.f,2.f*radius*scale);
        draw(p,plot(hub+V3{.20f,0,0}),{.20f,.43f,.28f,1},width);
    }
    const V3 extent{range,0.f,range};
    const auto deck=[&](const std::array<V3,4>& quad,Color color) {
        const std::array projected{plot(quad[0]),plot(quad[1]),plot(quad[2]),plot(quad[3])};
        minimapDeck(renderer_,projected,mx,my,mr-3.8f,color);
    };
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
            draw(plot(coursePoints[j].position),plot(coursePoints[i].position),courseTint,2.65f);
        }
    }
    const auto target=race.freeDrive() && guidance?navigation->target():std::optional<Waypoint>{};
    if (target) {
        const auto path=navigation->path();
        const auto routeLine=[&](Color color,float width) {
            for (std::size_t i=1;i<path.size();++i) draw(plot(path[i-1]),plot(path[i]),color,width);
        };
        routeLine({routeColor.r,routeColor.g,routeColor.b,.26f},6.f);
        routeLine(routeColor,2.7f);
    }

    std::vector<V3> occupied;
    occupied.reserve(mapWorld.waypoints().size()+1u);
    const auto inCircle=[=](V3 p,float inset) { return std::hypot(p.x-mx,p.z-my)<mr-inset; };
    const auto pin=[&](const Waypoint& place,bool active) {
        if (race.freeDrive() && !mapWaypointVisible(place,carClass,driverLevel)) return;
        const auto point=plot(place.position);
        if (!inCircle(point,8.5f)) return;
        constexpr std::array offsets{V3{},V3{0,0,-15},V3{13,0,8},V3{-13,0,8},V3{0,0,17},
            V3{13,0,-13},V3{-13,0,-13}};
        for (const auto offset:offsets) {
            const auto badge=point+offset;
            if (!inCircle(badge,10.5f) ||
                std::any_of(occupied.begin(),occupied.end(),[&](V3 prior) {
                    return rf::flatDistance(prior,badge)<14.f;
                })) continue;
            const auto sign=placeSign(place);
            if (rf::flatDistance(badge,point)>2.f)
                draw(point,badge,{sign.color.r,sign.color.g,sign.color.b,.58f},.85f);
            placeBadge(renderer_,badge,sign,.64f,false,active);
            occupied.push_back(badge);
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
        const V3 next=plot(race.track.at(race.track.gateDistance(progress.passed)).position);
        if (std::hypot(next.x-mx,next.z-my)<mr-7.f) {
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
            disk(renderer_,point.x,point.z,selected?5.25f:3.85f,outline);
            if (selected) disk(renderer_,point.x,point.z,4.35f,white);
            disk(renderer_,point.x,point.z,selected?3.05f:2.55f,color);
        } else if (selected) {
            const auto heading=rf::normalized(point-V3{mx,0,my});
            const auto tip=V3{mx,0,my}+heading*(mr-19.f);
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
    const V3 radarOrigin{mx,0,my};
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
        renderer_.roundedRect(screen.x-width*.5f,screen.z+7.f,width,12.f,2.5f,{.02f,.06f,.084f,.89f});
        label(flight->callsign(),screen.x-width*.5f+3.f,screen.z+7.13f,9.f,contact,Mono);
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
    constexpr V3 north{0,0,1};
    const V3 northRim=V3{mx,0,my}+V3{rf::dot(north,mapRight),0,-rf::dot(north,mapForward)}*(mr-10.f);
    disk(renderer_,northRim.x,northRim.z,8.f,{.016f,.045f,.06f,.98f});
    label("N",northRim.x-measure("N",11.f,Mono)*.5f,northRim.z-7.f,11.f,white,Mono);
    const auto surface=race.terrain().ground(v.state.position.x,v.state.position.z).material.surface;
    const auto link=open?city.highway().contact(v.state.position):std::nullopt;
    const bool atMotorPark=open && northstar::reserved(playerPosition);
    std::string_view road=track.name;
    if (link) {
        const auto& section=city.highway().sections()[link->section];
        road=section.mainline()?section.name:"Highway";
    } else if (atMotorPark) {
        road=northstar::edge(playerPosition,northstar::Route::Pit)<=0.f?"Pit lane":
            northstar::edge(playerPosition,northstar::Route::Oval)<=0.f?"Oval":
            northstar::edge(playerPosition,northstar::Route::Course)<=0.f?"Infield course":"Paddock";
    } else if (open) {
        const auto& street=city.streets()[city.nearestRoad(v.state.position).street];
        road=street.rampDirection?"Highway":street.name;
    }
    const auto streetName=upper(road);
    const auto surfaceName=upper(surfaceSpec(surface).name);
    const auto localDistrict=minimapDistrict_.update(playerPosition);
    const auto districtName=atMotorPark?"NORTHSTAR MOTOR PARK":
        open && airport::contains(playerPosition)?"GLASSPORT AIRPORT":localDistrict;
    if (!glance) label(districtName,mx-measure(districtName,13.f,Mono)*.5f,478.f,13.f,{.75f,.91f,.96f,1},Mono);
    label(streetName,mx-measure(streetName,12.f,Mono)*.5f,656.f,12.f,white,Mono);
    if (!glance) label(surfaceName,mx-measure(surfaceName,10.f,Mono)*.5f,673.f,10.f,{.65f,.75f,.80f,1},Mono);

    constexpr float dialX=1127.f,dialY=527.f;
    constexpr float first=160.f*rf::pi/180.f,last=380.f*rf::pi/180.f,middle=(first+last)*.5f;
    constexpr Color healthy{.49f,.94f,.56f,1.f}, caution{1.f,.73f,.30f,1.f}, critical{1.f,.29f,.28f,1.f};
    const auto mixColor=[](Color a,Color b,float t) {
        return Color{rf::mix(a.r,b.r,t),rf::mix(a.g,b.g,t),rf::mix(a.b,b.b,t),rf::mix(a.a,b.a,t)};
    };
    const auto integrityColor=integrity<.50f?mixColor(critical,caution,integrity*2.f):mixColor(caution,healthy,integrity*2.f-1.f);
    const bool wrecked=integrity<=0.f,empty=v.fuel<=.001f;
    const std::string_view state=wrecked?"WRECKED":empty?(electric?"BATTERY EMPTY":"OUT OF FUEL"):integrity<.30f?"CRITICAL":integrity<.87f?"DAMAGED":"READY";
    const auto indicatedSpeed=std::to_string(std::clamp(int(std::round(units::speed(v.speed,units_))),0,550));
    if (glance) {
        // The numeric speed stays fixed while the boost and RPM rails fill.
        // Show routine condition data again at a stop. Warnings have priority.
        constexpr float left=1080.f,edge=1252.f;
        const float rpm=rf::clamp(v.rpm/std::max(1.f,v.spec().redline));
        const float fraction=rf::clamp(v.fuel/std::max(.01f,v.spec().tank));
        const auto tone=rpm>.935f?warning:track.accent;
        capsule(left,588.f,edge-left,87.f,12.f,{.009f,.019f,.028f,.53f});
        label(indicatedSpeed,left+11.f,590.f,41.f,white,Display);
        right(std::string_view(units::speedSuffix(units_)).substr(1),edge-47.f,615.f,9.f,muted,Mono);
        right(electric && v.gear>0?"D":gearLabel(v.gear),edge-12.f,596.f,26.f,tone,Display);
        for (unsigned index=0;index<16u;++index)
            meter(left+11.f+9.5f*float(index),634.f,8.f,4.2f,rf::clamp(16.f*rpm-float(index)),index>13?warning:tone);
        if (v.hasNitrous()) {
            const float reserve=rf::clamp(v.nitrousKg/std::max(.001f,v.setup.nitrousCapacity));
            label("NOS",left+11.f,646.f,10.f,muted,Mono);
            for (unsigned index=0;index<4;++index)
                meter(left+39.f+20.f*float(index),651.f,17.f,5.f,rf::clamp(reserve*4.f-float(index)),
                    v.nitrousFlow>.025f?white:routeColor);
        } else label(electric?"BATTERY":"FUEL",left+11.f,646.f,10.f,muted,Mono);
        meter(left+(v.hasNitrous()?124.f:69.f),651.f,v.hasNitrous()?36.f:91.f,5.f,fraction,
            fraction<.21f?warning:Color{.55f,.81f,.86f,1});
        if (integrity<.87f || fraction<.19f) {
            capsule(left,563.f,edge-left,20.f,6.f,{.012f,.026f,.037f,.82f});
            label(integrity<.87f?std::string(state)+" "+std::to_string(std::lround(100.f*integrity))+"%":
                std::string(electric?"LOW BATTERY":"LOW FUEL"),left+10.f,566.f,11.f,warning,Mono);
        }
    } else if (compactDrivingHud_) {
        constexpr float left=1080.f,rightEdge=1252.f;
        capsule(left,576.f,rightEdge-left,112.f,14.f,{.012f,.026f,.037f,.68f});
        label(indicatedSpeed,left+12.f,581.f,39.f,white,Display);
        right(std::string_view(units::speedSuffix(units_)).substr(1),rightEdge-52.f,607.f,9.f,muted,Mono);
        right(electric && v.gear>0?"D":gearLabel(v.gear),rightEdge-12.f,585.f,27.f,track.accent,Display);
        if (!freeRoam || glance)
            label(std::to_string(std::lround(integrity*100.f))+"%",left+12.f,633.f,12.f,integrityColor,Mono);
        right(state,rightEdge-12.f,632.f,10.f,empty || wrecked?warning:muted,Mono);
        const float rpm=rf::clamp(v.rpm/std::max(1.f,v.spec().redline));
        meter(left+12.f,622.f,rightEdge-left-24.f,4.f,rpm,rpm>.94f?warning:track.accent);
        const float fuel=rf::clamp(v.fuel/v.spec().tank);
        label(electric?"BAT":"FUEL",left+12.f,655.f,9.f,muted,Mono);
        meter(left+48.f,659.f,48.f,4.f,fuel,fuel<.22f?warning:Color{.49f,.73f,.81f,1});
        if (v.hasNitrous()) {
            label("NOS",left+106.f,655.f,9.f,muted,Mono);
            meter(left+132.f,659.f,28.f,4.f,v.nitrousKg/v.setup.nitrousCapacity,
                v.nitrousFlow>.03f?routeColor:Color{.50f,.73f,.91f,1});
        }
    } else {
        disk(renderer_,dialX,dialY+2.f,116.f,{.008f,.015f,.024f,.40f});
        disk(renderer_,dialX,dialY,115.f,{.043f,.072f,.088f,.97f});
        disk(renderer_,dialX,dialY,107.f,{.025f,.039f,.053f,.96f});
        const auto dialArc=[&](float r,float a,float b,float thickness,Color from,Color to) {
            renderer_.arc(dialX,dialY,r,a,b,thickness,from,to);
        };
        const auto dim=[](Color c) { return Color{c.r*.23f,c.g*.28f,c.b*.32f,.94f}; };
        dialArc(110.f,first,middle,7.5f,dim(critical),dim(caution));
        dialArc(110.f,middle,last,7.5f,dim(caution),dim(healthy));
        if (integrity>0.f)
            dialArc(110.f,first,rf::mix(first,last,integrity),7.5f,mixColor(dim(integrityColor),integrityColor,.62f),integrityColor);

        const float maxRpm=std::ceil(v.spec().redline*.001f)*1000.f;
        const auto angleForRpm=[&](float rpm) { return rf::mix(first,last,rf::clamp(rpm/maxRpm)); };
        const float redLine=angleForRpm(v.spec().redline*.90f),needle=angleForRpm(v.rpm);
        constexpr Color tick{.65f,.75f,.80f,1.f}, dimRpm{.156f,.218f,.256f,1.f};
        dialArc(93.f,first,redLine,5.4f,dimRpm,dimRpm);
        dialArc(93.f,redLine,last,5.4f,dim(critical),critical);
        dialArc(93.f,first,std::min(needle,redLine),5.4f,routeColor,track.accent);
        if (needle>redLine) dialArc(93.f,redLine,needle,5.4f,caution,critical);
        for (int thousand=0;thousand<=int(maxRpm*.001f);++thousand) {
            const float at=angleForRpm(float(thousand)*1000.f),c=std::cos(at),s=std::sin(at);
            renderer_.line(dialX+c*83.f,dialY+s*83.f,dialX+c*88.f,dialY+s*88.f,tick,1.4f);
            if (thousand%(electric?4:2)==0 || thousand==int(maxRpm*.001f)) {
                const auto number=std::to_string(thousand);
                label(number,dialX+c*74.f-measure(number,11.f,Mono)*.5f,dialY+s*74.f-7.f,11.f,tick,Mono);
            }
        }
        const float pointerX=std::cos(needle),pointerY=std::sin(needle);
        renderer_.line(dialX+pointerX*87.f,dialY+pointerY*87.f,dialX+pointerX*99.f,dialY+pointerY*99.f,white,2.15f);
        const auto dialLabel=[&](std::string_view text,float y,float size,Color color,Face face=Mono) {
            label(text,dialX-measure(text,size,face)*.5f,y,size,color,face);
        };
        dialLabel(electric?"MOTOR RPM x1000":"RPM x1000",470.f,10.5f,muted);
        dialLabel(indicatedSpeed,485.f,58.f,white,Display);
        dialLabel(std::string_view(units::speedSuffix(units_)).substr(1),548.f,11.f,muted);
        capsule(dialX-20.f,567.f,40.f,31.f,8.f,{.104f,.166f,.19f,.95f});
        dialLabel(electric && v.gear>0?"D":gearLabel(v.gear),565.f,25.f,track.accent,Display);
        label(electric?"EV":v.automatic?"AUTO":"MAN",dialX+27.f,574.f,9.5f,muted,Mono);
        if (!freeRoam) dialLabel("INTEGRITY  "+std::to_string(std::lround(integrity*100.f))+"%",603.f,11.f,integrityColor);
        dialLabel(state,freeRoam?607.f:618.f,9.f,empty?warning:muted);

        constexpr float fuelX=1002.f, width=250.f;
        dashboard({fuelX,649.f,width,40.f},integrityColor);
        const auto component=[&](float left,std::string_view name,std::string_view value,float pct) {
            label(name,left,655.f,10.f,muted,Mono);
            right(value,left+103.f,654.f,11.f,white,Mono);
            meter(left,674.f,103.f,4.f,pct,pct<.22f?warning:Color{.49f,.73f,.81f,1});
        };
        const float fuel=rf::clamp(v.fuel/v.spec().tank),engine=rf::clamp(1.f-v.damage.engine);
        component(fuelX+13.f,electric?"BATTERY":"FUEL",electric?decimal(v.fuel)+" kWh":fuelText(v.fuel,units_),fuel);
        component(fuelX+134.f,electric?"MOTORS":"ENGINE",std::to_string(std::lround(engine*100.f))+"%",engine);

        constexpr float telemetry=821.f,telemetryWidth=164.f;
        dashboard({telemetry,586.f,telemetryWidth,102.f},track.accent);
        if (v.hasNitrous()) {
            const float fill=rf::clamp(v.nitrousKg/v.setup.nitrousCapacity);
            const Color active=v.nitrousFlow>.03f?routeColor:fill<.15f?warning:Color{.50f,.73f,.91f,1};
            dashboard({telemetry,491.f,telemetryWidth,47.f},active);
            label("NOS",telemetry+12.f,497.f,12.f,active,Mono);
            right(decimal(units::mass(v.nitrousKg,units_),2)+" / "+decimal(units::mass(v.setup.nitrousCapacity,units_),2)+units::massSuffix(units_),
                telemetry+telemetryWidth-12.f,497.f,10.f,white,Mono);
            meter(telemetry+12.f,520.f,telemetryWidth-24.f,6.f,fill,active);
        }
        const bool lifting=v.downforce<=-5.f;
        label(lifting?"LIFT":"DOWNFORCE",telemetry+12.f,596.f,10.f,muted,Mono);
        right(decimal(units::force(std::abs(v.downforce),units_),units::imperial(units_)?0:2)+units::forceSuffix(units_),telemetry+telemetryWidth-13.f,594.f,13.f,lifting?warning:white,Mono);
        label("TIRE GRIP",telemetry+12.f,620.f,10.f,muted,Mono);
        for (unsigned wheel=0;wheel<v.wheels.size();++wheel) {
            const auto& tire=v.wheels[wheel];
            const float left=telemetry+12.f+float(wheel%2)*73.f,y=641.f+float(wheel/2)*20.f;
            constexpr std::array<std::string_view,4> positions{"FL","FR","RL","RR"};
            label(positions[wheel],left,y+1.f,9.f,muted,Mono);
            const auto fill=tire.hydroplaning>.20f?Color{.36f,.74f,1.f,1}:tire.skid>.30f?warning:track.accent;
            meter(left+18.f,y+5.f,47.f,4.f,tire.grounded?std::max(tire.gripUsed,tire.skid):0.f,fill);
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
        const float left=compactDrivingHud_?1080.f:821.f, width=compactDrivingHud_?172.f:164.f;
        dashboard({left,545.f,width,26.f},alertColor);
        label(alert,left+(width-measure(alert,12.5f,Display))*.5f,550.f,12.5f,alertColor,Display);
    }
    constexpr std::array<std::string_view,unsigned(CameraView::Count)> cameraNames{
        "Chase","Close chase","Hood","Cockpit","Front bumper","Far chase"};
    if (!glance) right(frontView?"Front view":cameraNames[unsigned(view)],1251.f,695.f,11.f,muted);
    if (!glance && !progress.done() && race.countdown()<=0.f) {
        const auto service=career && v.disabled()?std::string_view("Request tow"):
            race.freeDrive()&&!career?std::string_view("Service car"):std::string_view("Reset car");
        dashboard({241.f,656.f,112.f,30.f},track.accent);
        label("R",252.f,662.f,13.f,track.accent,Mono);
        label(service,273.f,662.f,12.f,white);
        dashboard({361.f,656.f,87.f,30.f},routeColor);
        label("M",371.f,662.f,13.f,routeColor,Mono);
        label("Map",392.f,662.f,12.f,white);
        dashboard({456.f,656.f,109.f,30.f},race.carLights?track.accent:muted);
        label("L",466.f,662.f,13.f,race.carLights?track.accent:muted,Mono);
        label(race.carLights?"Lights auto":"Lights off",484.f,662.f,12.f,white);
    }

    std::string notification;
    bool lapNotice=false;
    if (race.freeDrive() && v.disabled()) notification="R  TO SERVICE CAR";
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
        dashboard({431,y,418,47},color);
        label(notification,640.f-measure(notification,16,Mono)*.5f,y+12.f,16,color,Mono);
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
