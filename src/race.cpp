#include "race.hpp"
#include "car_rating.hpp"
#include "legacy_vehicle_limits.hpp"

#include <jsd/project.hpp>
#include <algorithm>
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
constexpr std::array<Driver,fieldSize> drivers{{
    {"YOU", "Player", .99f,.89f,8.1f,1,0, {.64f,.96f,.17f,1}},
    {"MARA VALE", "Late braker", 1.00f,.91f,8.0f,.95f,.35f, {.93f,.25f,.095f,1},.81f},
    {"KENZO ITO", "Precision", .965f,.81f,8.7f,.98f,-.34f, {.08f,.52f,.95f,1},.79f},
    {"INEZ SOL", "Overtaker", .95f,.86f,7.6f,.91f,.72f, {.92f,.63f,.08f,1},.77f},
    {"LIO RUSK", "Defender", .915f,.78f,6.9f,.83f,-.72f, {.59f,.16f,.92f,1},.75f},
    {"SAM NORTH", "Conservative", .86f,.67f,5.9f,.94f,.10f, {.89f,.91f,.88f,1},.70f},
    {"NOOR KHAN", "Momentum", .925f,.75f,6.6f,.90f,-.24f, {.10f,.77f,.64f,1},.76f},
    {"TESS KELL", "Developing", .815f,.64f,5.0f,.79f,.52f, {.86f,.14f,.38f,1},.68f}
}};
float laneLimit(const Track& track) { return track.halfWidth()-1.36f; }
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

const Driver& driver(unsigned index) { return drivers.at(index); }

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
    racers.front().vehicle.place(world_,ground,forward);
}
Race::Race(Venue venue,CarClass model,Tune tune,unsigned laps,const Order& grid,bool freeDrive,RaceGrid mode,
           const OpenWorld* map,std::optional<RaceRules> rules)
    : track(venue),world_(worldSettings()),field_(drivers),laps_(std::max(1u,laps)),freeDrive_(freeDrive),openWorld_(map),
      weatherSurface_(track,map) {
    timeout_=std::max(350.f,track.length()*float(laps_)/11.f+124.f);
    if (freeDrive_) countdown_=0.f;
    const unsigned entries=freeDrive_ || mode==RaceGrid::Solo?1u:fieldSize;
    const bool drag=!freeDrive_ && trackInfo(venue).type==EventType::Drag;
    if (rules && entries>1) {
        const auto& challenge=venueChallenge(venue,rules->skill);
        const unsigned skill=unsigned(rules->skill);
        brakingMargin_=challenge.braking;
        for (unsigned i=1;i<entries;++i) {
            auto& driver=field_[i];
            const float rank=float(i-1)/float(fieldSize-2);
            driver.pace=rf::mix(.84f,1.01f,rank)*challenge.pace;
            driver.nerve=rf::mix(.64f,.91f,rank)*challenge.nerve;
            driver.reaction=rf::mix(5.2f,8.5f,rank)*challenge.reaction;
            driver.consistency=rf::mix(.78f,.965f,rank)+std::array{-.045f,0.f,.025f}[skill];
            driver.line*=challenge.line;
            driver.power=rf::mix(.69f,.86f,rank)*std::array{.83f,1.f,1.14f}[skill];
        }
    }
    Tune npcTune;
    if (entries>1) {
        const auto bracket=rules?divisionTune(rules->performance):Tune{};
        const bool sameDivision=!rules || performanceClass(model,bracket)==performanceClass(model,tune);
        const bool sameClass=careerCarRating(model,bracket).raceClass==careerCarRating(model,tune).raceClass;
        if (sameDivision && sameClass) npcTune=bracket;
        else npcTune.parts=tune.parts;
    }
    racers.reserve(entries);
    const auto& spec=carSpec(model);
    const float distance=track.length()*float(laps_);
    const float energy=freeDrive_?spec.tank*.45f:spec.electric?std::min(spec.tank*.90f,9.f+distance*.00062f):
        4.32f+distance*.00078f;
    for (unsigned i=0;i<entries;++i) {
        const auto position=entries==1?0u:unsigned(std::find(grid.begin(),grid.end(),i)-grid.begin());
        racers.push_back({Vehicle(world_,model,i==0?tune:npcTune,i?field_[i].color:spec.color,energy),{}, {}});
        auto& racer=racers.back();
        const float s=freeDrive_?-14.f:drag?-4.5f:-8.f-8.f*float(position/2);
        racer.gridLane=freeDrive_?-1.82f:entries==1?0.f:drag?(float(position)-3.5f)*3.56f:position%2?-2.17f:2.17f;
        racer.vehicle.setup.torque*=field_[i].power;
        racer.aiOffset=racer.gridLane;
        if (openWorld_) continue;
        racer.vehicle.place(world_,track,s,racer.gridLane);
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
    world_.staticTriangleMesh(highway.triangles(),.67f);
    trafficCones_.reserve(highway.medianOpenings().size()*HighwayMedianOpening::coneCount);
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
}
const RacingLine& Race::racingLine() const {
    const auto& car=racers.front().vehicle;
    if (!racingLine_) racingLine_.emplace(track,car.spec());
    racingLine_->update(car,weatherSurface_);
    return *racingLine_;
}

bool Race::recoverWater(Racer& racer) {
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
    const auto [position,forward]=city.closestStreetRecovery(current,rf::transformVector(car.pose(1.f),{0,0,1}));
    racer.vehicle.place(world_,position,forward);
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
    if (!freeDrive_ && trackInfo(track.venue()).type==EventType::Drag) {
        const float look=std::max(10.f,speed*.62f);
        const V3 aim=track.lane(p.s+look,racer.gridLane)-v.state.position;
        const float steer=rf::clamp(std::atan2(2.f*v.spec().wheelbase*rf::dot(aim,side),
            std::max(10.f,rf::dot(aim,aim)))/v.steerRange()-v.state.angularVelocity.y*.10f,-1.f,1.f);
        const float target=cooling?std::max(0.f,22.f-(p.s-track.length())*.27f):105.f;
        const float brake=rf::clamp((speed-target)/8.f);
        const float launchDelay=std::max(0.f,8.5f-d.reaction)*.047f;
        return {elapsed()<launchDelay?0.f:rf::clamp((target-speed)*.22f)*(1.f-brake),brake,steer,0.f,false};
    }
    const float oscillation=std::sin(p.s*.071f+float(i)*3.65f)*(1.f-d.consistency);
    const float width=laneLimit(track);
    const float nextCurve=track.curvatureAt(p.s+std::max(12.f,speed*.62f));
    const float line=rf::clamp(nextCurve*16.f,-1.0f,1.0f);
    float targetOffset=cooling?-width*.54f+d.line*.13f:d.line+line+oscillation*2.7f;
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
        if (ahead<room) {
            room=ahead;
            float pass=rf::clamp(o.offset+(p.offset>=o.offset?2.8f:-2.8f),-width,width);
            if (std::abs(pass-o.offset)<2.16f)
                pass=rf::clamp(o.offset+(p.offset>=o.offset?-2.9f:2.9f),-width,width);
            const float cornerRoom=rf::clamp((.041f-std::abs(nextCurve))*36.f);
            targetOffset=rf::mix(targetOffset,pass,(.38f+d.nerve*.39f)*cornerRoom);
            if (ahead>0 && std::abs(o.offset-p.offset)<2.26f) {
                const float headway=(v.spec().length+other.vehicle.spec().length)*.5f+2.1f+speed*(i?.32f:.24f);
                traffic=std::max(3.4f,other.vehicle.longitudinalSpeed()+(ahead-headway)*.56f);
            }
        }
    }
    const float departure=rf::clamp((elapsed()-.6f)/3.35f);
    targetOffset=rf::mix(racer.gridLane,targetOffset,departure);
    targetOffset=rf::clamp(targetOffset,-width,width);
    if (p.distance>track.halfWidth()*.69f) targetOffset=0.f;
    racer.aiOffset+=rf::clamp(targetOffset-racer.aiOffset,-dt*(1.9f+d.nerve),dt*(1.9f+d.nerve));
    const float look=rf::clamp(5.3f+speed*.37f,6.45f,18.4f);
    const V3 aim=track.lane(p.s+look,racer.aiOffset)-v.state.position;
    const float lateral=rf::dot(aim,side);
    const float desiredAngle=std::atan2(2.f*v.spec().wheelbase*lateral,std::max(4.f,rf::dot(aim,aim))) - v.damage.alignment*.064f;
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
    const float lateralLimit=9.80665f*physical*(.40f+.18f*d.nerve)*(.78f+.22f*d.pace)*(i?.84f:1.f);
    const float braking=9.80665f*physical*(.43f+.16f*d.nerve)*(i?.92f:1.f);
    const float horizon=rf::clamp(speed*speed/(2*braking)+17.f,36.f,132.f);
    const bool loose=surface.loose>.35f;
    float target=cooling?(loose?17.f:22.f):(loose?(i?40.f:45.f):(i?51.f:63.f))*d.pace;
    const float brakingMargin=(loose?15.3f:12.4f)*brakingMargin_;
    for (float ds=0;ds<horizon;ds+=2.6f) {
        const float turnCap=std::sqrt(lateralLimit/std::max(.001f,std::abs(track.curvatureAt(p.s+ds))));
        target=std::min(target,std::sqrt(turnCap*turnCap+2.f*braking*std::max(0.f,ds-brakingMargin)));
    }
    target=std::min(target,traffic);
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
    const float throttle=rf::clamp((target-speed+1.4f)/6.f)*(1.f-brake);
    return {throttle,brake,racer.steerMemory,0,false};
}
void Race::placeReset(Racer& racer,float s,float offset) {
    racer.vehicle.place(world_,track,s,offset);
    racer.progress.relocate(track,racer.vehicle.state.position);
    racer.progress.distance=s;
    racer.stuck=racer.reverseTime=racer.steerMemory=0;
    racer.advanceMark=s;
    racer.withoutProgress=0.f;
    racer.input={};
    ++racer.recoveries;
    racer.vehicle.fuel=std::max(0.f,racer.vehicle.fuel-.12f);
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
bool Race::resetPlayer() {
    auto& player=racers.front();
    if (freeDrive_) {
        auto& car=player.vehicle;
        if (!persistentCondition_) {
            car.damage={};
            car.bodyDirt=car.bodyWetness=0.f;
            for (auto& wheel:car.wheels) wheel.soil=0.f;
            if (!openWorld_) car.fuel=car.spec().tank*.45f;
            else if (car.fuel<=.001f) car.fuel=2.f;
            car.nitrousKg=car.setup.nitrousCapacity;
        }
        if (openWorld_) {
            const auto [position,forward]=openWorld_->recoveryPoint(car.state.position,
                rf::transformVector(car.pose(1.f),{0,0,1}));
            car.place(world_,position,forward);
            player.input={};
            ++player.recoveries;
            return true;
        }
        placeReset(player,player.progress.projection.s-3.f,player.gridLane);
        return true;
    }
    if (finished_ || player.progress.done() || countdown_>0.f) return false;
    const float gate=track.gateDistance(player.progress.passed);
    const float farthest=std::min(player.progress.distance-5.f,gate-7.f);
    for (float shift:{0.f,6.f,12.f,18.f,26.f,36.f}) {
        const float distance=farthest-shift;
        // Never place the player ahead of their validated distance or on the next checkpoint plane.
        const float margin=std::min(4.1f,track.halfWidth()-1.5f);
        const auto where=track.at(distance);
        for (const float lane:{0.f,2.35f,-2.35f,margin,-margin}) {
            const V3 position=track.lane(distance,lane,player.vehicle.spec().ride);
            const auto occupied=std::any_of(racers.begin()+1,racers.end(),[&](const Racer& racer) {
                const auto& car=racer.vehicle;
                const V3 relative=car.state.position-position;
                const float frontSpace=(player.vehicle.spec().length+car.spec().length)*.5f+1.5f;
                const float sideSpace=(player.vehicle.spec().width+car.spec().width)*.5f+.75f;
                return std::abs(relative.y)<2.5f && std::abs(rf::dot(relative,where.tangent))<frontSpace &&
                       std::abs(rf::dot(relative,where.side))<sideSpace;
            });
            if (occupied) continue;
            placeReset(player,distance,lane);
            return true;
        }
    }
    return false;
}

void Race::tick(float dt,const Control& input,bool demo) {
    if (finished_ && racers.front().progress.finish<=0.f)
        return;
    const float running=std::max(0.f,dt-countdown_);
    countdown_=std::max(0.f,countdown_-dt);
    if (!finished_) elapsed_+=double(running);
    if (openWorld_) {
        auto& player=racers.front();
        player.input=input;
        player.impactCooldown=std::max(0.f,player.impactCooldown-dt);
        traffic_.apply(world_,terrain(),player.vehicle,weather(),dt);
        player.vehicle.apply(world_,terrain(),input,dt,weather().wind);
        releaseRoadsideSigns(dt);
        world_.step(dt);
        player.vehicle.finishTick(world_);
        traffic_.finishTick(world_);
        collisions(dt);
        updateDebris(dt);
        settleRoadsideSigns(dt);
        if (!recoverWater(player) && outsideCity(player.vehicle.state.position)) resetPlayer();
        return;
    }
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
        } else {
            racer.input={0,ended?.31f:.9f,0,0,false};
        }
        const float fuel=v.fuel;
        v.apply(world_,terrain(),racer.input,dt,weather().wind);
        if (finished_) v.fuel=fuel;
    }
    releaseRoadsideSigns(dt);
    world_.step(dt);
    for (auto& racer:racers)
        racer.vehicle.finishTick(world_);
    collisions(dt);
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
