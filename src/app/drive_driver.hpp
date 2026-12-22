#pragma once
#include "drive_route.hpp"
#include "drive_clearance.hpp"
#include "race.hpp"

namespace relay::app::drive {

// A path-following benchmark controller. The route is unchanged by a pass.
// Decisions are made at 30 Hz, independent of presentation and capture rates.
class Driver {
    const Itinerary& route_;
    std::vector<V3> centreline_;
    double progress_{};
    float distance_{},speed_,accel_{},offset_{},lateral_{},desiredOffset_{};
    float target_{},room_{},wait_{},lastSteer_{};
    unsigned substep_{},passing_{},cooldown_{};
    unsigned following_{},followingTicks_{};
    bool blockedPass_{};
    static constexpr float step=1.f/240.f;
    static V3 left(V3 forward) { return rf::normalized(rf::cross(V3{0,1,0},forward)); }
    Pose shifted(float s,float offset) const {
        auto p=route_.at(s);
        p.position+=left(p.heading)*offset;
        return p;
    }
    // Signed lateral offsets, relative to the route. Most streets guide the
    // inside lane, while motorway guidance normally follows the outside lane.
    struct Lanes {
        float width{};
        bool inside{},outside{};
        bool permits(float shift) const {
            return std::abs(std::abs(shift)-width)<.22f && (shift>0.f?inside:outside);
        }
    };
    static Lanes adjacent(const Pose& p) {
        const auto& city=cityLayout();
        const auto deck=city.highway().contact(p.position,.4f);
        if (deck && std::abs(deck->height-p.position.y)<1.2f) {
            const auto& road=city.highway().sections()[deck->section];
            const float distance=std::abs(deck->offset);
            if (!road.mainline() || rf::dot(p.heading,deck->direction)*Highway::travelSign(std::copysign(1.f,deck->offset))<.96f ||
                distance<Highway::laneCenter(0)-.5f || distance>Highway::laneCenter(2)+.5f) return {};
            return {Highway::laneWidth,distance>=Highway::laneCenter(1)-.5f,distance<=Highway::laneCenter(1)+.5f};
        }
        const auto ref=city.nearestRoad(p.position,true);
        const auto& road=city.streets()[ref.street];
        const auto point=road.project(p.position);
        const float width=road.laneWidth(),distance=std::abs(point.offset);
        if (road.lanesPerDirection()<2 || road.travelDirection() || road.rampDirection || width<3.15f ||
            std::abs(city.streetElevation(road,point.along,point.offset)-p.position.y)>1.2f ||
            rf::dot(p.heading,road.heading(point.along,point.offset>0.f))<.96f ||
            distance<width*.5f-.45f || distance>(float(road.lanesPerDirection())-.5f)*width+.45f ||
            std::min(point.along,road.length-point.along)<22.f) return {};
        return {width,distance>=1.5f*width-.45f,distance<=(float(road.lanesPerDirection())-1.5f)*width+.45f};
    }
    bool corridor(float shift,float reach,V3 forward) const {
        if (route_.ends.back()-distance_<reach) return false;
        for (float d=0.f;;d=std::min(d+9.f,reach)) {
            const auto p=route_.at(distance_+d);
            if (rf::dot(p.heading,forward)<.965f || !adjacent(p).permits(shift)) return false;
            if (d>=reach) return true;
        }
    }

    void choose(const Race& race,std::span<const TrafficCar> vehicles) {
        const auto path=route_.at(distance_);
        const auto forward=path.heading,side=left(forward);
        const auto& car=race.racers.front().vehicle;
        const float wet=rf::clamp(race.weather().wetness);
        const float preview=5.f+speed_*.46f;
        const auto ahead=route_.at(distance_+preview);
        const auto far=route_.at(distance_+std::max(38.f,speed_*2.6f));
        const float bend=rf::dot(forward,far.heading);
        const float turn=std::atan2(rf::dot(ahead.heading,side),rf::dot(ahead.heading,forward));
        lastSteer_=std::clamp((turn*car.spec().wheelbase/preview+.11f*(desiredOffset_-offset_)-lateral_*.065f)/
                               std::max(.08f,car.steerRange()),-1.f,1.f);
        // Look ahead through the bend before applying the service brakes.
        const float cruise=std::min(path.speed,ahead.speed+1.6f)*(.95f-.07f*wet);
        target_=std::min(cruise,std::sqrt(9.f*std::max(0.f,route_.ends.back()-distance_))+.75f);
        const float headway=1.05f+.48f*wet;
        const auto lanes=adjacent(path);
        const float passLane=desiredOffset_!=0.f?std::abs(desiredOffset_):lanes.width;
        struct Gap { float metres=500.f,velocity=0.f; unsigned id{}; bool clear=true,aligned=false; };
        Gap home,inside,outside;
        float behind=-500.f;
        bool passed=false;
        auto swept=drive_clearance::envelope(car,forward);
        swept.velocity=forward*speed_+side*lateral_;
        bool brakeEarly=false;
        for (const auto& traffic:vehicles) {
            const auto& npc=traffic.vehicle;
            const auto delta=npc.state.position-path.position;
            float lon=rf::dot(delta,forward);
            if (lon< -145.f || lon>195.f || std::abs(rf::dot(delta,side))>46.f) continue;
            const auto ref=route_.at(std::max(0.f,distance_+lon));
            if (std::abs(ref.position.y-npc.state.position.y)>2.7f) continue;
            const auto axis=ref.heading;
            const auto across=left(axis);
            const auto diff=npc.state.position-ref.position;
            if (lon>0.f) lon+=rf::dot(diff,axis);
            const float lat=rf::dot(diff,across);
            const float rate=rf::dot(npc.state.velocity,axis),drift=rf::dot(npc.state.velocity,across);
            const auto nose=rf::transformVector(npc.pose(1.f),{0,0,1});
            if (lon>0.f && lon<64.f && !brakeEarly) {
                const auto box=drive_clearance::envelope(npc,nose);
                // Predict actual occupied space, including the direction of
                // the lane change, separately from route-based following.
                brakeEarly=drive_clearance::closing(swept,box,.8f+.38f*wet);
            }
            const float parallel=std::abs(rf::dot(nose,axis)),cross=std::abs(rf::dot(nose,across));
            const float length=.5f*(car.spec().length+npc.spec().length*parallel+npc.spec().width*cross)+.55f;
            const float width=.5f*(car.spec().width+npc.spec().width*parallel+npc.spec().length*cross)+.37f;
            const float gap=lon-length;
            const float horizon=std::clamp(gap/std::max(3.f,speed_-rate),0.f,2.4f);
            // A fast car approaching from behind can move across our blind spot
            // during the lane change, even if its centre is clear right now.
            const float projected=lat+drift*(lon<0.f?2.4f:horizon);
            const auto occupied=[&](float lane){
                return std::abs(lat-lane)<width || std::abs(projected-lane)<width ||
                    (lat-lane)*(projected-lane)<0.f;
            };
            const auto check=[&](Gap& lane,float centre) {
                if (!occupied(centre)) return;
                if (lon>-length-9.f-std::max(0.f,rate-speed_)*2.8f &&
                    gap<std::max(14.f,speed_*.88f)+std::max(0.f,speed_-rate)*1.9f)
                    lane.clear=false;
                if (lon>0.f && gap<lane.metres) lane={gap,rate,traffic.id,lane.clear,rf::dot(nose,axis)>.80f};
            };
            check(home,0.f);
            if (passLane>0.f) {
                check(inside,passLane);
                check(outside,-passLane);
            }
            if (traffic.id==passing_) {
                behind=lon;
                if (lon< -length-7.f) passed=true;
            }
        }
        if (cooldown_) --cooldown_;
        if (passing_ && (passed || behind< -300.f)) {
            if (passed) {
                ++overtakes;
                if (blockedPass_) ++blockedOvertakes;
            }
            passing_=0;
        }
        if (following_!=home.id || home.metres>30.f) followingTicks_=0;
        following_=home.id;
        if (home.id && home.metres<=30.f) ++followingTicks_;
        const float closing=std::max(0.f,speed_-home.velocity);
        const bool blocked=home.aligned && (home.velocity<3.f || (followingTicks_>=30 && speed_<cruise*.6f));
        const bool approach=home.metres<std::max(29.f,speed_*2.7f) &&
            home.metres>std::max(blocked?5.9f:10.f,closing*1.6f);
        if (!cooldown_ && desiredOffset_==0.f && std::abs(offset_)<.1f && home.id && home.aligned && approach &&
            home.velocity>=-.35f && home.velocity+3.f<cruise && bend>.971f) {
            const float reach=std::max({50.f,home.metres+38.f,speed_*3.8f});
            for (const float shift:{lanes.width,-lanes.width}) {
                const auto& gap=shift>0.f?inside:outside;
                if (!lanes.permits(shift) || !gap.clear || gap.metres<home.metres+20.f ||
                    !corridor(shift,reach,forward)) continue;
                desiredOffset_=shift;
                passing_=home.id;
                blockedPass_=blocked;
                ++passAttempts;
                if (blocked) ++blockedPassAttempts;
                break;
            }
        }
        const auto& other=(desiredOffset_!=0.f?desiredOffset_:offset_)>0.f?inside:outside;
        const float displacement=std::abs(offset_);
        if (desiredOffset_!=0.f) {
            // Cancel before committing if a new car closes the selected gap.
            // Once alongside, hold the passing lane until the return is clear.
            const bool abort=displacement<.65f && (!other.clear || !lanes.permits(desiredOffset_));
            const bool ending=bend<.955f || !adjacent(far).permits(desiredOffset_);
            if (abort || (home.clear && (!passing_ || ending || !other.clear))) {
                desiredOffset_=0.f;
                passing_=0;
                cooldown_=30;
            }
        }
        room_=500.f;
        const auto follow=[&](const Gap& lane,float buffer=2.7f) {
            if (lane.metres>250.f) return;
            room_=std::min(room_,lane.metres);
            const float v=std::max(0.f,lane.velocity);
            const float remain=std::max(0.f,lane.metres-buffer);
            const float safe=std::sqrt(v*v+10.5f*remain);
            const float flow=v+(remain-headway*v)*.62f;
            target_=std::min(target_,std::max(0.f,std::min(safe,flow)));
        };
        if (displacement<2.70f || desiredOffset_==0.f) {
            // Leave steering room behind a stationary obstacle. Roll gently
            // into a confirmed gap, never translating sideways at a standstill.
            const bool reserve=desiredOffset_==0.f && blocked && home.id && (lanes.inside || lanes.outside);
            const bool creep=desiredOffset_!=0.f && blockedPass_ && speed_<3.f && home.metres>1.65f;
            follow(home,reserve?6.5f:creep?1.6f:2.7f);
        }
        if (displacement>.70f || desiredOffset_!=0.f) follow(other);
        // The stopping constraint is independent of normal cruise smoothing.
        if (brakeEarly) target_=std::min(target_,std::max(0.f,speed_-4.f));
        if (room_<1.55f) target_=0.f;
        wait_=speed_<.25f?wait_+8.f*step:0.f;
        if (wait_>95.f) throw std::runtime_error("Benchmark blocked by traffic at "+std::to_string(distance_)+" m");
    }
    void align(Race& race,const Pose& p) const {
        auto& car=race.racers.front().vehicle;
        const auto dir=p.heading;
        const float yaw=.5f*std::atan2(dir.x,dir.z),pitch=-.5f*std::asin(std::clamp(dir.y,-1.f,1.f));
        auto body=car.state;
        body.rotation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                       -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        body.position=p.position+V3{0,car.spec().ride+car.setup.rideOffset,0};
        body.velocity=dir*speed_;
        body.angularVelocity={0,std::tan(lastSteer_*car.steerRange())*speed_/car.spec().wheelbase,0};
        car.restoreMotion(race.world(),body);
        if (distance_<.1f) {
            car.settleWheelContacts(race.terrain());
            for (unsigned j=0;j<4;++j) car.wheels[j].omega=speed_/car.spec().radius(j<2);
        }
        car.bodyWetness=.95f;
    }
public:
    unsigned overtakes{},passAttempts{},blockedOvertakes{},blockedPassAttempts{},contacts{},brakingTicks{};
    Control input{};
    explicit Driver(const Itinerary& route):route_(route),speed_(route.frames.front().speed) {
        for (float s=0.f;s<route_.ends.back();s+=3.f) centreline_.push_back(route_.at(s).position);
    }
    std::span<const V3> reserveAhead() const {
        const auto i=std::min(centreline_.size(),std::size_t(distance_/3.f));
        return std::span<const V3>(centreline_).subspan(i,std::min<std::size_t>(155,centreline_.size()-i));
    }
    bool done() const { return distance_>=route_.ends.back(); }
    Pose pose() const {
        auto p=shifted(distance_,offset_);
        p.heading=rf::normalized(p.heading+left(p.heading)*(lateral_/std::max(3.f,speed_)));
        p.speed=speed_;
        return p;
    }
    void tick(Race& race) { tick(race,race.traffic()); }
    void tick(Race& race,std::span<const TrafficCar> vehicles) {
        if (substep_++%8==0) {
            choose(race,vehicles);
            align(race,pose());
        }
        const float request=std::clamp((target_-speed_)*1.8f,-7.f,4.25f);
        const float jerk=room_<3.f+speed_*.67f?58.f:11.f;
        accel_+=std::clamp(request-accel_,-jerk*step,jerk*step);
        if (room_<1.55f) accel_=-10.5f;
        speed_=std::max(0.f,speed_+accel_*step);
        if (room_<.65f || (speed_<.01f && target_<=0.f)) speed_=0.f;
        const float dv=(desiredOffset_-offset_)*4.3f-lateral_*3.95f;
        const float lateralLimit=std::min(2.6f,speed_*.65f);
        lateral_=std::clamp(lateral_+std::clamp(dv,-3.6f,3.6f)*step,-lateralLimit,lateralLimit);
        offset_+=lateral_*step;
        progress_+=double(speed_)*step;
        distance_=std::min(route_.ends.back(),float(progress_));
        input.brake=rf::clamp((-accel_-.13f)/7.6f);
        if (speed_<.5f && target_<.5f) input.brake=.72f;
        input.throttle=input.brake>.01f?0.f:rf::clamp(.13f+.000082f*speed_*speed_+.17f*accel_);
        input.steer=lastSteer_;
        input.holdAtRest=speed_<.1f && target_<.1f;
        if (input.brake>.05f) ++brakingTicks;
    }
};
}
