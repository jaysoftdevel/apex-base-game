#include "race.hpp"
#include "car_rating.hpp"
#include "legacy_vehicle_limits.hpp"
#include "race/grid.hpp"

#include <jsd/project.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <fstream>
#include <map>
#include <numeric>
#include <tuple>
#include <utility>
#include "race/timing.hpp"

namespace relay {

using namespace race_detail;

namespace {
// A persistent ID identifies a driver. Grid indices only identify race slots.
constexpr std::array<std::string_view,rivalCount> rivalNames{
    "FINN PARK","ZOE BRANT","NICO ROSE","ALMA MORI","RAVI DAY",
    "KAI HARPER","LUNA WATTS","TESS KELL","HUGO REED","BO MIN",
    "ADA NOVAK","JAN SILVA","ELI SOTO","MAE VEGA","LUCA RENE",
    "NIA COLE","TAO FENG","SAM NORTH","ZARA REYES","KEI SATO",
    "PIA FALCO","ELIO LIMA","ARLO PAGE","LEA NOEL","RIO BLAKE",
    "MO DIAZ","ALEX CHOI","LIV WYNN","LEON BECK","NOOR KHAN",
    "SOFIA WONG","LIO RUSK","AKIRA ONO","SOL HAYES","IRIS WU",
    "VIK SHAH","ALBA RUIZ","MILO VOSS","UMA BELL","MAX DUVAL",
    "KIARA FOX","JACE LI","AMIR NASH","SKYE DAVIS","REI KATO",
    "EVAN KING","YARA COSTA","INEZ SOL","KENZO ITO","MARA VALE"
};
constexpr std::array<std::string_view,7> styles{
    "Late braker","Precision","Overtaker","Defender","Momentum","Smooth","Trail braker"
};
constexpr std::array<Color,7> liveries{{
    {.93f,.25f,.095f,1},{.08f,.52f,.95f,1},{.92f,.63f,.08f,1},{.59f,.16f,.92f,1},
    {.89f,.91f,.88f,1},{.10f,.77f,.64f,1},{.86f,.14f,.38f,1}
}};
constexpr auto roster=[] {
    std::array<Driver,rivalCount+1> all{};
    all[0]={"YOU","Player",.99f,.89f,8.1f,1,0,{.64f,.96f,.17f,1}};
    for (unsigned i=0;i<rivalCount;++i) {
        const float k=float(i)/float(rivalCount-1);
        const unsigned style=(i*3+i/7)%styles.size();
        const float line=std::array{.28f,-.29f,.49f,-.48f,.10f,-.23f,.39f}[style];
        all[i+1]={rivalNames[i],styles[style],.884f+.116f*k,
            .739f+.16f*k+(style==0 || style==2?.025f:0.f),7.25f+2.16f*k,
            .89f+.085f*k+(style==1 || style==5?.015f:0.f),line,
            liveries[i%liveries.size()],.923f+.057f*k,i+1,2*(i+1)};
    }
    return all;
}();
float laneLimit(const Track& track) { return track.halfWidth()-1.36f; }
float stagingThrottle(const Vehicle& car,const Driver& driver) {
    return car.spec().electric?0.f:.19f+.28f*driver.nerve;
}
jsd::WorldSettings worldSettings() {
    jsd::WorldSettings settings;
    settings.workers=2;
    settings.collectContactMotion=true;
    settings.maxBodies=16000;
    return settings;
}
bool outsideCity(V3 p) {
    const auto& city=cityLayout();
    const auto [lo,hi]=city.bounds();
    return p.y<lo.y || p.x<lo.x-25.f || p.x>hi.x+25.f || p.z<lo.z-25.f || p.z>hi.z+25.f;
}
}

const Driver& driver(unsigned identity) { return roster.at(identity); }

const Driver& gridDriver(Venue venue,DriverSkill difficulty,unsigned slot,bool championship) {
    if (!slot) return roster.front();
    if (slot>=fieldSize) throw std::out_of_range("Invalid race slot");
    // Disjoint skill bands. A fixed seed keeps a championship field together
    // through every round and resume. Other grids vary with the event ID.
    constexpr std::array<unsigned,4> cuts{0,17,34,rivalCount};
    const unsigned tier=unsigned(difficulty), start=cuts.at(tier);
    const unsigned count=cuts.at(tier+1)-start;
    const unsigned seed=championship?13u:unsigned(venue);
    // Stagger the seven selections, then order strongest first. Step five
    // is coprime to both band lengths, so nobody fills two slots.
    std::array<unsigned,fieldSize-1> ids{};
    for (unsigned i=0;i<ids.size();++i)
        ids[i]=start+1+(seed*7u+seed/17u*3u+5u*i)%count;
    std::ranges::sort(ids,std::greater<>{});
    return driver(ids[slot-1]);
}

GarageAccess garageAccess(const Vehicle& car) { return garageAccess(car,cityLayout().garage()); }
GarageAccess garageAccess(const Vehicle& car,const GarageSite& site) {
    if (!site.parked(car.state.position) || rf::transformVector(car.pose(1.f),{0,1,0}).y<.56f)
        return GarageAccess::Away;
    return rf::flatDistance({},car.state.velocity)<=GarageSite::entrySpeed?GarageAccess::Ready:GarageAccess::Stop;
}

bool fuelBayReady(const Vehicle& car,const FuelSite& site) {
    return rf::dot(car.state.velocity,car.state.velocity)<=FuelSite::entrySpeed*FuelSite::entrySpeed &&
        site.parked(car.state.position) &&
        rf::transformVector(car.pose(1.f),{0,1,0}).y>.56f;
}

Race::Race(Venue venue,CarClass model,Tune tune,unsigned laps,const Order& grid,bool freeDrive,RaceGrid mode,
           std::optional<RaceRules> rules)
    : Race(venue,model,tune,laps,grid,freeDrive,mode,nullptr,rules) {}
Race::Race(const OpenWorld& map,CarClass model,Tune tune,V3 ground,V3 forward)
    : Race(map.district(ground),model,tune,1,initialGrid(),true,RaceGrid::Solo,&map,{}) {
    if (!airport::vehicleAccess(ground,true)) {
        const auto publicRoad=map.recoveryPoint(ground,forward);
        ground=publicRoad.first;
        forward=publicRoad.second;
    }
    racers.front().vehicle.place(world_,ground,forward);
    racers.front().vehicle.settleWheelContacts(terrain());
}
Race::Race(Venue venue,CarClass model,Tune tune,unsigned laps,const Order& grid,bool freeDrive,RaceGrid mode,
           const OpenWorld* map,std::optional<RaceRules> rules)
    : track(venue),world_(worldSettings()),field_{},laps_(std::max(1u,laps)),freeDrive_(freeDrive),openWorld_(map),
      weatherSurface_(track,map) {
    timeout_=std::max(350.f,track.length()*float(laps_)/11.f+124.f);
    if (freeDrive_) countdown_=0.f;
    const unsigned entries=freeDrive_ || mode==RaceGrid::Solo?1u:fieldSize;
    const bool drag=!freeDrive_ && trackInfo(venue).type==EventType::Drag;
    for (unsigned i=0;i<entries;++i)
        field_[i]=gridDriver(venue,rules?rules->skill:DriverSkill::Skilled,i,mode==RaceGrid::Championship);
    if (rules && entries>1) {
        const auto& challenge=venueChallenge(venue,rules->skill);
        const unsigned skill=unsigned(rules->skill);
        brakingMargin_=challenge.braking*std::array{.97f,.945f,.93f}[skill];
        for (unsigned i=1;i<entries;++i) {
            auto& driver=field_[i];
            driver.pace*=(.42f+.58f*challenge.pace)*std::array{1.055f,1.072f,1.09f}[skill];
            driver.nerve=rf::clamp(driver.nerve*(.45f+.55f*challenge.nerve)+.041f+.009f*skill);
            driver.reaction*=challenge.reaction*std::array{1.11f,1.16f,1.22f}[skill];
            driver.consistency=rf::clamp(driver.consistency+std::array{-.012f,.019f,.035f}[skill]);
            driver.line*=challenge.line*.91f;
            driver.power+=std::array{-.008f,.018f,.035f}[skill];
            if (drag && rules->skill==DriverSkill::Expert) driver.power=1.025f;
        }
    }
    std::array<GridEntry,fieldSize> lineup{{{model,tune}}};
    if (entries>1) lineup=classGrid(venue,model,tune);
    racers.reserve(entries);
    const float distance=track.length()*float(laps_);
    for (unsigned i=0;i<entries;++i) {
        const auto position=entries==1?0u:unsigned(std::find(grid.begin(),grid.end(),i)-grid.begin());
        const auto& entry=lineup[i];
        const auto& spec=carSpec(entry.model);
        const float energy=freeDrive_?spec.tank*.45f:spec.electric?std::min(spec.tank*.90f,9.f+distance*.00062f):
            4.32f+distance*.00078f;
        racers.push_back({Vehicle(world_,entry.model,entry.tune,i?field_[i].color:spec.color,energy),{}, {}});
        auto& racer=racers.back();
        racer.gridTune=entry.tune;
        const float s=freeDrive_?-14.f:drag?-4.5f:-8.f-8.f*float(position/2);
        racer.gridStation=s;
        racer.gridLane=freeDrive_?-1.82f:entries==1?0.f:drag?(float(position)-3.5f)*3.56f:position%2?-2.17f:2.17f;
        racer.vehicle.setup.torque*=field_[i].power;
        racer.aiOffset=racer.gridLane;
        if (openWorld_) continue;
        racer.vehicle.place(world_,track,s,racer.gridLane);
        racer.vehicle.settleWheelContacts(terrain());
        racer.progress.relocate(track,racer.vehicle.state.position);
        racer.progress.distance=s;
        racer.advanceMark=s;
    }
    const auto [lo,hi]=cityLayout().bounds();
    jsd::BodySettings bottom;
    bottom.motion=jsd::MotionType::Static;
    bottom.position={(lo.x+hi.x)*.5f,-21.f,(lo.z+hi.z)*.5f};
    bottom.halfExtent={(hi.x-lo.x)*.5f+45.f,1.f,(hi.z-lo.z)*.5f+45.f};
    world_.box(bottom);
    const auto& highway=cityLayout().highway();
    motorwayStructure_=world_.staticTriangleMesh(highway.triangles(),.67f);
    trafficCones_.reserve((highway.medianOpenings().size()+1u)*HighwayMedianOpening::coneCount);
    jsd::BodySettings cone;
    cone.motion=jsd::MotionType::Dynamic;
    cone.continuous=true;
    cone.mass=3.1f;
    cone.friction=.54f;
    cone.restitution=.12f;
    cone.angularDampingPerSecond=.40f;
    for (const auto& opening:highway.medianOpenings()) {
        const auto& road=highway.sections()[opening.section];
        for (unsigned index=0;index<HighwayMedianOpening::coneCount;++index) {
            cone.position=road.at(opening.coneStation(index)).center+V3{0,TrafficCone::halfHeight+.006f,0};
            trafficCones_.push_back({world_.cylinder(cone,TrafficCone::halfHeight,TrafficCone::radius)});
        }
    }
    const auto& city=cityLayout();
    const auto& airportGap=city.airportMedianOpening();
    const auto& airportRoad=city.streets()[airportGap.section];
    for (unsigned index=0;index<HighwayMedianOpening::coneCount;++index) {
        cone.position=airportRoad.at(airportGap.coneStation(index));
        cone.position.y=city.elevation(cone.position.x,cone.position.z)+TrafficCone::halfHeight+.006f;
        trafficCones_.push_back({world_.cylinder(cone,TrafficCone::halfHeight,TrafficCone::radius)});
    }
}
const RacingLine& Race::racingLine() const {
    const auto& car=racers.front().vehicle;
    if (!racingLine_) racingLine_.emplace(track,car.spec());
    racingLine_->update(car,weatherSurface_);
    return *racingLine_;
}

bool Race::recoverWater(Racer& racer,std::span<const V3> route) {
    const auto& city=cityLayout();
    const auto& car=racer.vehicle;
    const auto unsafe=[&](V3 p) {
        if (!city.waterAt(p.x,p.z)) return false;
        const auto street=city.waterCrossing(p.x,p.z);
        if (street && p.y>=*street-.19f) return false;
        if (city.highway().contact(p,.19f)) return false;
        const auto deck=promenade_?promenade_->top(p.x,p.z):std::nullopt;
        return !deck || p.y<deck->height-.19f;
    };
    const V3 current=car.state.position,previous=car.previous.position;
    if (!unsafe(current) && (rf::flatDistance(current,previous)<.64f || !unsafe(rf::mix(previous,current,.5f))))
        return false;
    const bool player=freeDrive_ && &racer==&racers.front();
    const auto heading=player?recoveryHeading(route):rf::transformVector(car.pose(1.f),{0,0,1});
    auto [position,forward]=city.closestStreetRecovery(current,heading);
    // The nearest shore can be on the wrong side of a two-way street. With
    // guidance active try the matching legal lane on the same road first.
    if (player && route.size()>1u && rf::dot(heading,forward)<0.f) {
        const auto& road=city.streets()[city.nearestRoad(position,true).street];
        if (!road.travelDirection()) {
            const float s=road.project(position).along;
            const bool ahead=rf::dot(heading,road.heading(s,true))>=0.f;
            const auto candidate=road.at(s,road.laneCenter(ahead,0));
            V3 lane{candidate.x,city.elevation(candidate.x,candidate.z),candidate.z};
            if (!unsafe(lane) && city.islandClearance(lane)>=2.7f && rf::flatDistance(position,lane)<24.f) {
                position=lane;
                forward=road.heading(s,ahead);
            }
        }
    }
    if (player) setArrivalHeading(forward);
    racer.vehicle.place(world_,position,forward);
    racer.vehicle.settleWheelContacts(terrain());
    racer.progress.relocate(track,racer.vehicle.state.position);
    racer.input={};
    racer.stuck=racer.withoutProgress=racer.reverseTime=0.f;
    ++racer.recoveries;
    if (&racer==&racers.front()) ++waterRecoveries_;
    return true;
}

Control Race::ai(unsigned i,float dt,bool cooling) {
    auto& racer=racers[i];
    const auto& v=racer.vehicle;
    const auto& d=field_[i];
    const auto p=racer.progress.projection;
    const auto now=track.at(p.s);
    const auto pose=rf::compose(v.state.position,v.state.rotation);
    const V3 forward=rf::transformVector(pose,{0,0,1}), side=rf::transformVector(pose,{1,0,0});
    const float speed=std::max(0.f,v.longitudinalSpeed());
    const float direction=rf::dot(forward,now.tangent);
    const auto tractionThrottle=[&](float pedal) {
        float spin=0.f;
        for (unsigned wheel=0;wheel<v.wheels.size();++wheel) {
            const auto& tire=v.wheels[wheel];
            const float drive=wheel<2?v.spec().frontDrive:1.f-v.spec().frontDrive;
            if (tire.grounded && drive>.05f) spin=std::max(spin,tire.slipRatio);
        }
        return pedal*rf::clamp(1.f-std::max(0.f,spin-.19f)*1.12f,.45f,1.f);
    };
    if (!freeDrive_ && trackInfo(track.venue()).type==EventType::Drag) {
        const float look=std::max(10.f,speed*.62f);
        const V3 aim=track.lane(p.s+look,racer.gridLane)-v.state.position;
        const float desiredAngle=std::atan2(2.f*v.spec().wheelbase*rf::dot(aim,side),
            std::max(10.f,rf::dot(aim,aim)))-v.steeringBias();
        const float steer=rf::clamp(desiredAngle/v.steerRange()-v.state.angularVelocity.y*.10f,-1.f,1.f);
        const float target=cooling?std::max(0.f,22.f-(p.s-track.length())*.27f):105.f;
        const float brake=rf::clamp((speed-target)/8.f);
        const float launchDelay=std::max(.039f,.44f-d.reaction*.036f);
        if (i && elapsed()<launchDelay) return {stagingThrottle(v,d),.96f,steer,0.f,false};
        const float throttle=tractionThrottle(rf::clamp((target-speed)*.22f)*(1.f-brake));
        const bool boost=i && !cooling && v.hasNitrous() && v.nitrousKg>0.f && throttle>.92f && speed>14.f &&
            std::abs(steer)<.15f && v.shiftTimer<=0.f;
        return {throttle,brake,steer,0.f,false,boost?1.f:0.f};
    }
    const float oscillation=std::sin(p.s*.071f+float(i)*3.65f)*(1.f-d.consistency);
    // Reserve room for the whole chassis on a bend. A centre-only
    // target lets a sideways nose or long rear quarter clip the verge.
    const float body=.5f*v.spec().width*std::abs(rf::dot(side,now.side))+
        (.5f*v.spec().length+std::abs(v.spec().massCenter()))*std::abs(rf::dot(forward,now.side));
    const float width=std::max(0.f,std::min(laneLimit(track),track.halfWidth()-body-.24f));
    const float nextCurve=track.curvatureAt(p.s+std::max(9.f,speed*.43f));
    const float farCurve=track.curvatureAt(p.s+std::max(21.f,speed*.85f));
    const float line=rf::clamp(nextCurve*44.f-farCurve*16.f,-width*.30f,width*.30f);
    float targetOffset=cooling?-width*.54f+d.line*.13f:d.line+line+oscillation*1.25f;
    float traffic=1000.f;
    float room=1000.f;
    for (unsigned j=0;j<racers.size();++j) {
        if (j==i || racers[j].progress.retired || racers[j].vehicle.disabled())
            continue;
        const auto& other=racers[j];
        const auto o=other.progress.projection;
        const float ahead=track.gap(p.s,o.s);
        if (ahead<-5.3f || ahead>std::max(22.f,speed*.68f+8.f) || std::abs(o.offset-p.offset)>3.15f)
            continue;
        if (ahead>=0.f && ahead<room) {
            room=ahead;
            const float separation=(v.spec().width+other.vehicle.spec().width)*.5f+.70f;
            const auto clear=[&](float offset) {
                if (std::abs(offset-o.offset)<separation) return false;
                for (unsigned k=0;k<racers.size();++k) {
                    if (k==i || k==j || racers[k].progress.retired) continue;
                    const auto projection=racers[k].progress.projection;
                    const float gap=track.gap(p.s,projection.s);
                    if (gap>-6.f && gap<ahead+7.f && std::abs(offset-projection.offset)<separation) return false;
                }
                return true;
            };
            const float passSide=p.offset>=o.offset?1.f:-1.f;
            const float first=rf::clamp(o.offset+passSide*(separation+.38f),-width,width);
            const float second=rf::clamp(o.offset-passSide*(separation+.38f),-width,width);
            const float cornerRoom=rf::clamp((.041f-std::abs(nextCurve))*36.f);
            const float pass=clear(first)?first:clear(second)?second:targetOffset;
            targetOffset=rf::mix(targetOffset,pass,(.49f+d.nerve*.43f)*cornerRoom);
            if (std::abs(o.offset-p.offset)<separation) {
                const float headway=(v.spec().length+other.vehicle.spec().length)*.5f+1.6f+speed*(.39f-.13f*d.nerve);
                traffic=std::max(3.4f,other.vehicle.longitudinalSpeed()+(ahead-headway)*.56f);
            }
        }
    }
    const float departure=rf::clamp((elapsed()-.6f)/3.35f);
    targetOffset=rf::mix(racer.gridLane,targetOffset,departure);
    targetOffset=rf::clamp(targetOffset,-width,width);
    const bool circulating=!track.motorway() && (cityLayout().islandClearance(now.position)<12.f ||
        cityLayout().islandClearance(track.at(p.s+11.f).position)<10.f);
    if (circulating) targetOffset=rf::clamp(targetOffset,-.68f,.36f);
    if (p.distance>track.halfWidth()*.69f) targetOffset=0.f;
    racer.aiOffset+=rf::clamp(targetOffset-racer.aiOffset,-dt*(1.9f+d.nerve),dt*(1.9f+d.nerve));
    const float bend=rf::clamp((std::max(std::abs(now.curvature),std::abs(nextCurve))-.012f)*26.f);
    const float look=circulating?rf::clamp(2.6f+speed*.23f,3.35f,6.5f):
        rf::mix(rf::clamp(5.3f+speed*.37f,6.45f,18.4f),rf::clamp(3.9f+speed*.24f,4.8f,10.f),bend);
    const float projected=p.offset+rf::dot(v.state.velocity,now.side)*.32f;
    const float escape=projected-rf::clamp(projected,-width,width);
    const float aimOffset=rf::clamp(racer.aiOffset-escape*.82f,-width,width);
    const V3 aim=track.lane(p.s+look,aimOffset)-v.state.position;
    const float lateral=rf::dot(aim,side);
    const float desiredAngle=std::atan2(2.f*v.spec().wheelbase*lateral,std::max(4.f,rf::dot(aim,aim))) - v.steeringBias();
    const float yawDamping=v.state.angularVelocity.y*rf::mix(.16f,.052f,rf::clamp(speed/24.f));
    float steer=rf::clamp((desiredAngle-yawDamping)/v.steerRange(),-1.f,1.f);
    if (direction<.31f && speed<4.f)
        steer=lateral>=0?1.f:-1.f;
    racer.steerMemory+=rf::clamp(steer-racer.steerMemory,-dt*d.reaction,dt*d.reaction);
    const auto surface=weatherSurface_.outdoorContact(track.surfaceAt(p.s,racer.aiOffset));
    float waterRisk=0.f;
    for (const auto& wheel:v.wheels) waterRisk=std::max(waterRisk,wheel.hydroplaning);
    const bool wet=surface.surface==Surface::Wet || surface.surface==Surface::WetConcrete || surface.waterDepth>.0006f;
    const auto physical=surface.grip*v.setup.grip*(wet?v.setup.rainGrip:1.f)*
        (1.f-.28f*waterRisk);
    const bool loose=surface.loose>.35f;
    const float control=i?rf::clamp((d.reaction-5.f)/9.f):0.f;
    const float lateralLimit=9.80665f*physical*(.45f+.20f*d.nerve+.065f*control)*(.78f+.22f*d.pace)*(loose?.81f:wet?.93f:1.f);
    const float braking=9.80665f*physical*(.48f+.18f*d.nerve+.045f*control)*(loose?.87f:1.f);
    const float horizon=rf::clamp(speed*speed/(2*braking)+25.f,40.f,345.f);
    float target=cooling?(loose?17.f:22.f):(loose?46.f:78.f)*d.pace;
    const float brakingMargin=(loose?14.f:10.1f)*brakingMargin_;
    for (float ds=0;ds<horizon;ds+=ds<126.f?2.6f:4.2f) {
        const float turnCap=std::sqrt(lateralLimit/std::max(.001f,std::abs(track.curvatureAt(p.s+ds))));
        target=std::min(target,std::sqrt(turnCap*turnCap+2.f*braking*std::max(0.f,ds-brakingMargin)));
    }
    target=std::min(target,traffic);
    if (std::abs(escape)>.24f && projected*p.offset>0.f)
        target=std::min(target,std::max(6.f,speed-std::min(5.f,3.f*std::abs(escape))));
    if (p.distance>track.halfWidth()+.55f || direction<.74f)
        target=std::min(target,5.8f+std::max(0.f,direction)*8.6f);
    const float wornTire=*std::max_element(v.damage.tires.begin(),v.damage.tires.end());
    target*=1.f-.29f*std::max(v.damage.body,wornTire);
    if (racer.caution>0.f) target=std::min(target,12.f+8.f*(1.f-rf::clamp(racer.caution/4.f)));
    target*=1.f+oscillation*.13f;
    racer.reverseTime=std::max(0.f,racer.reverseTime-dt);
    if (racer.reverseTime>0)
        return {.47f,0,-racer.steerMemory*.85f,0,true};
    if (speed<2.1f && racer.stuck>1.36f && racer.stuck<1.36f+dt*1.1f) {
        racer.reverseTime=1.09f;
        return {.52f,0,-racer.steerMemory,0,true};
    }
    const float brake=rf::clamp((speed-target-.65f)/(cooling?8.8f:6.1f));
    const float throttle=tractionThrottle(rf::clamp((target-speed+1.4f)/5.f)*(1.f-brake));
    const bool boost=i && !cooling && !loose && !wet && v.hasNitrous() && v.nitrousKg>0.f && v.shiftTimer<=0.f &&
        throttle>.94f && speed>16.f && target-speed>8.f && direction>.98f && std::abs(racer.steerMemory)<.12f &&
        std::abs(nextCurve)<.006f && std::abs(farCurve)<.0045f;
    return {throttle,brake,racer.steerMemory,0,false,boost?1.f:0.f};
}
void Race::placeReset(Racer& racer,float s,float offset,float sign) {
    racer.vehicle.place(world_,track.lane(s,offset),track.at(s).tangent*sign);
    racer.vehicle.settleWheelContacts(terrain());
    racer.progress.relocate(track,racer.vehicle.state.position);
    racer.progress.distance=s;
    racer.stuck=racer.reverseTime=racer.steerMemory=0;
    racer.advanceMark=s;
    racer.withoutProgress=0.f;
    racer.input={};
    ++racer.recoveries;
    if (!freeDrive_) racer.vehicle.fuel=std::max(0.f,racer.vehicle.fuel-.12f);
}
void Race::rescue(Racer& racer,bool automatic) {
    const float gateS=track.gateDistance(racer.progress.passed);
    const float previousGate=racer.progress.started()?track.gateDistance(racer.progress.passed-1):-34.f;
    const float moved=racer.progress.distance-racer.lastRescueAt;
    if (!racer.consecutiveRescues || moved>36.f) racer.consecutiveRescues=0;
    racer.lastRescueAt=racer.progress.distance;
    const float s=std::clamp(racer.progress.distance-11.f-float(racer.consecutiveRescues)*5.f,previousGate-6.f,gateS-13.f);
    placeReset(racer,s,automatic?.46f*racer.gridLane:0.f);
    racer.caution=3.f+float(racer.consecutiveRescues)*.55f;
    ++racer.consecutiveRescues;
}
void Race::setTrafficEnabled(bool enabled) {
    if (trafficEnabled_==enabled) return;
    if (!enabled) {
        traffic_.clear(world_);
        std::erase_if(impacts_,[](const RaceImpact& event) { return event.racer==fieldSize; });
    }
    trafficEnabled_=enabled;
}

void Race::updatePitService(float dt) {
    auto& car=racers.front().vehicle;
    if (!northstar::inPitBox(car.state.position) || car.speed>.5f ||
        rf::transformVector(car.pose(1.f),{0,1,0}).y<.8f) {
        pitSeconds_=0.f;
        return;
    }
    if (pitSeconds_>=serviceSeconds) return;
    pitSeconds_=std::min(serviceSeconds,pitSeconds_+dt);
    if (pitSeconds_<serviceSeconds) return;
    car.damage={};
    for (auto& wheel:car.wheels) {
        wheel.temperature=.29f;
        wheel.brakeHeat=wheel.treadRiseK=wheel.rubberSmoke=0.f;
    }
    car.settleWheelContacts(terrain());
}

void Race::tick(float dt,const Control& input,bool demo,std::span<const V3> route,DriveTimes* timing,
                std::span<const V3> reservedLane) {
    if (finished_ && racers.front().progress.finish<=0.f)
        return;
    if (freeDrive_) rememberHeading();
    const float running=std::max(0.f,dt-countdown_);
    countdown_=std::max(0.f,countdown_-dt);
    if (!finished_) elapsed_+=double(running);
    if (openWorld_) {
        // The benchmark owns one accumulator per replay step. Ordinary driving
        // never reads a profiling clock here or shares counters across threads.
        using Clock=std::chrono::steady_clock;
        auto stamp=timing?Clock::now():Clock::time_point{};
        const auto mark=[&](double DriveTimes::*field) {
            if (!timing) return;
            const auto now=Clock::now();
            timing->*field+=std::chrono::duration<double,std::milli>(now-stamp).count();
            stamp=now;
        };
        auto& player=racers.front();
        player.input=input;
        player.impactCooldown=std::max(0.f,player.impactCooldown-dt);
        if (trafficEnabled_) traffic_.apply(world_,terrain(),player.vehicle,weather(),dt,reservedLane);
        mark(&DriveTimes::traffic);
        updateAccessGates(dt);
        player.vehicle.apply(world_,terrain(),input,dt,weather().wind);
        releaseRoadsideSigns(dt);
        mark(&DriveTimes::vehicle);
        world_.step(dt);
        mark(&DriveTimes::physics);
        player.vehicle.finishTick(world_);
        if (trafficEnabled_) traffic_.finishTick(world_);
        if (!airport::vehicleAccess(player.vehicle.state.position,true)) {
            auto prior=player.vehicle.previous;
            if (!airport::vehicleAccess(prior.position,true)) resetPlayer(ResetMode::Position,route);
            else {
                prior.velocity={};
                prior.angularVelocity={};
                player.vehicle.restoreMotion(world_,prior);
                player.vehicle.settleWheelContacts(terrain());
            }
        }
        collisions(dt,timing);
        mark(&DriveTimes::contacts);
        updatePitService(dt);
        updateDebris(dt);
        settleRoadsideSigns(dt);
        if (!recoverWater(player,route) && outsideCity(player.vehicle.state.position)) resetPlayer(ResetMode::Position,route);
        mark(&DriveTimes::cleanup);
        return;
    }
    const bool drag=!freeDrive_ && trackInfo(track.venue()).type==EventType::Drag;
    const bool staged=drag || (!freeDrive_ && trackInfo(track.venue()).type==EventType::Staging);
    for (unsigned i=0;i<racers.size();++i) {
        auto& racer=racers[i];
        racer.impactCooldown=std::max(0.f,racer.impactCooldown-dt);
        racer.caution=std::max(0.f,racer.caution-dt);
        auto& v=racer.vehicle;
        const bool ended=racer.progress.done();
        if (racer.progress.finish>0.f && !v.disabled()) {
            if (!v.automatic) v.setAutomatic(true);
            const bool inverted=rf::transformVector(v.pose(1.f),{0,1,0}).y<.40f;
            racer.stuck=(v.speed<2.0f || inverted)?racer.stuck+dt:0.f;
            if (outsideCity(v.state.position) || racer.stuck>4.f || racer.progress.projection.distance>track.halfWidth()+25.f) {
                v.place(world_,track,racer.progress.projection.s,-.42f*laneLimit(track));
                v.settleWheelContacts(terrain());
                racer.progress.relocate(track,v.state.position);
                racer.stuck=racer.reverseTime=racer.steerMemory=0.f;
            }
            racer.input=ai(i,dt,true);
        } else if (!ended && !countdown_) {
            racer.input=i==0 && !demo?input:ai(i,dt);
            const bool upside=rf::transformVector(rf::compose({},v.state.rotation),{0,1,0}).y<.38f;
            const bool pinned=racer.progress.projection.distance>track.edgeOffset()-2.15f && v.speed<5.4f;
            racer.stuck=(v.speed<2.0f || upside || pinned)?racer.stuck+dt:0.f;
            if (racer.progress.distance-racer.advanceMark>8.f) {
                racer.advanceMark=racer.progress.distance;
                racer.withoutProgress=0.f;
            } else racer.withoutProgress+=dt;
            const float nextGate=track.gateDistance(racer.progress.passed);
            const float missed=track.gap(track.wrap(nextGate),racer.progress.projection.s);
            const bool gateMissed=missed>13.f && missed<47.f && racer.progress.projection.distance<track.edgeOffset()+.4f;
            const bool outside=outsideCity(v.state.position);
            if (!i && !demo && outside) resetPlayer();
            const bool recover=outside || racer.stuck>3.75f || racer.withoutProgress>7.8f || gateMissed ||
                racer.progress.projection.distance>track.halfWidth()+24.f || v.state.position.y<-29.f;
            if ((i || demo) && recover) {
                if (racer.consecutiveRescues<5 || racer.progress.distance-racer.lastRescueAt>36.f)
                    rescue(racer,true);
                else
                    racer.progress.retired=true;
            }
        } else if (i && !ended && staged && countdown_<.65f) {
            racer.input={stagingThrottle(v,field_[i]),.96f,0,0,false};
        } else {
            racer.input={0,ended?.31f:.9f,0,0,false};
        }
        const float fuel=v.fuel;
        v.apply(world_,terrain(),racer.input,dt,weather().wind);
        if (finished_) v.fuel=fuel;
    }
    releaseRoadsideSigns(dt);
    world_.step(dt);
    for (unsigned i=0;i<racers.size();++i) {
        auto& racer=racers[i];
        racer.vehicle.finishTick(world_);
        if (i>0u) racer.indicator.update(racer.vehicle,dt);
    }
    collisions(dt);
    if (!finished_ && running>0.f) updatePitService(running);
    for (auto& racer:racers)
        if (!racer.progress.done() || racer.progress.finish>0.f) recoverWater(racer);
    updateDebris(dt);
    settleRoadsideSigns(dt);
    if (finished_) {
        for (auto& racer:racers) racer.progress.relocate(track,racer.vehicle.state.position);
        return;
    }
    if (countdown_)
        return;
    if (freeDrive_) {
        racers.front().progress.relocate(track,racers.front().vehicle.state.position);
        return;
    }
    unsigned done=0;
    for (unsigned index=0;index<racers.size();++index) {
        auto& racer=racers[index];
        if (racer.vehicle.disabled() && !racer.progress.done())
            racer.progress.retired=true;
        auto& progress=racer.progress;
        const auto previous=progress.previous;
        const float from=progress.distance;
        const bool started=progress.started();
        progress.update(track,racer.vehicle.state.position,elapsed(),laps_,running);
        if (racers.size()>1u) recordPassage(index,from,previous,started,running);
        done+=progress.done();
    }
    afterPlayer_+=racers.front().progress.done()?dt:0.f;
    if (done==racers.size() || (persistentCondition_ && racers.front().progress.retired) ||
        elapsed_>=timeout_ || afterPlayer_>std::max(48.f,track.length()*float(laps_)*.011f))
        settle();
}
bool Race::skipFinishSequence() {
    if (finished_ || freeDrive_ || racers.front().progress.finish<=0.f) return false;
    settle();
    return finished_;
}
void Race::settle() {
    if (elapsed_<.1f)
        return;
    finished_=true;
    for (auto& racer:racers)
        if (!racer.progress.done())
            racer.progress.retired=true;
}

} // namespace relay
