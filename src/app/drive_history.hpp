#pragma once
#include "drive_driver.hpp"
#include "navigation.hpp"
#include <vector>

namespace relay {
// A benchmark is one free-drive player plus ambient cars. Keep the immutable
// city, mesh resources, terrain, route and all permanent physics bodies live.
// Body numbers of recycled objects must never be restored by value.
struct DriveSnapshot {
    using State=jsd::BodyState;
    std::vector<Racer> racers;
    AmbientTraffic traffic;
    WeatherFrame weather;
    V3 heading;
    WallContact contact;
    float gap,countdown,pit;
    double elapsed,roadsideTime;
    unsigned recoveries;
    decltype(Race::accessGates_) gates;
    std::vector<std::pair<jsd::Body,State>> persistent;
    struct Fragment { Debris piece; State state; float mass; };
    std::vector<Fragment> fragments;
    std::vector<std::size_t> fallen,moving;
    std::vector<std::pair<std::size_t,RoadsideSign>> signs;

    explicit DriveSnapshot(const Race& r):
        racers(r.racers),traffic(r.traffic_),weather(r.weather()),heading(r.lastDrivingHeading_),
        contact(r.wallContact_),gap(r.wallGap_),countdown(r.countdown_),pit(r.pitSeconds_),
        elapsed(r.elapsed_),roadsideTime(r.roadsideTime_),recoveries(r.waterRecoveries_),
        gates(r.accessGates_),fallen(r.fallenSigns_),moving(r.movingRoadsideSigns_) {
        const auto keep=[&](jsd::Body b) {
            if (b!=jsd::Body{}) persistent.emplace_back(b,r.world_.state(b));
        };
        for (auto& gate:gates) { keep(gate.body); keep(gate.blocker); }
        for (auto& cone:r.trafficCones_) keep(cone.body);
        for (auto& d:r.debris_)
            fragments.push_back({d,r.world_.state(d.body),float(r.world_.massProperties(d.body).massKg)});
        const auto saveSign=[&](std::size_t i) {
            auto s=r.roadsideSigns_[i];
            if (s.body!=jsd::Body{}) s.cachedState=r.world_.state(s.body);
            s.body={};
            signs.emplace_back(i,s);
        };
        for (auto i:fallen) saveSign(i);
        for (auto i:moving) if (!r.roadsideSigns_[i].broken) saveSign(i);
    }

    void restore(Race& r,const std::vector<RoadsideSign>& original) const {
        auto& world=r.world_;
        const auto place=[&](jsd::Body b,const State& s) {
            world.teleport(b,s.position,s.rotation);
            if (s.motion==jsd::MotionType::Dynamic) {
                world.velocity(b,s.velocity);
                world.angularVelocity(b,s.angularVelocity);
            }
        };
        r.impacts_.clear();
        r.roadsideImpacts_.clear();
        r.lastDrivingHeading_=heading;
        r.setWeather(weather);
        r.wallContact_=contact;
        r.wallGap_=gap;
        r.countdown_=countdown;
        r.pitSeconds_=pit;
        r.elapsed_=elapsed;
        r.roadsideTime_=roadsideTime;
        r.waterRecoveries_=recoveries;
        r.accessGates_=gates;
        r.traffic_.clear(world);
        for (auto& part:r.debris_) world.remove(part.body);
        r.debris_.clear();
        while (!r.roadsideSignBodies_.empty())
            r.removeRoadsideBody(r.roadsideSigns_[r.roadsideSignBodies_.begin()->second]);
        r.racers=racers;
        for (auto& player:r.racers) place(player.vehicle.body,player.vehicle.state);
        for (auto& [body,state]:persistent) place(body,state);
        r.traffic_=traffic;
        for (auto& npc:r.traffic_.cars_) {
            auto& car=npc.vehicle;
            TrafficCar replacement(world,car.model,car.color,npc.id);
            car.body=replacement.vehicle.body;
            place(car.body,car.state);
        }
        for (auto& part:fragments) {
            auto piece=part.piece;
            jsd::BodySettings shape;
            shape.position=part.state.position;
            shape.rotation=part.state.rotation;
            shape.halfExtent=piece.halfExtent;
            shape.mass=part.mass;
            shape.restitution=.22f;
            shape.friction=.6f;
            shape.angularDampingPerSecond=.5f;
            piece.body=(crashPart(piece.panel)&wheelCrashParts)?
                world.cylinder(shape,piece.halfExtent.y,piece.halfExtent.x):world.box(shape);
            place(piece.body,part.state);
            r.debris_.push_back(piece);
        }
        r.roadsideSigns_=original;
        r.fallenSigns_=fallen;
        r.movingRoadsideSigns_=moving;
        for (auto& [i,sign]:signs) r.roadsideSigns_[i]=sign;
        r.roadsideActorTiles_.clear();
        r.activeRoadsideTiles_.clear();
        r.refreshRoadsideBodies();
        for (auto i:moving) {
            r.createRoadsideBody(i);
            auto& prop=r.roadsideSigns_[i];
            world.motionType(prop.body,jsd::MotionType::Dynamic);
            place(prop.body,prop.cachedState);
        }
    }
};

namespace app::drive {
struct Checkpoint {
    double at;
    Driver pilot;
    Navigation nav;
    unsigned leg;
    DriveSnapshot state;
    std::size_t window;
    unsigned remaining;
    float transfer;
    Checkpoint(double t,const Driver& p,const Navigation& n,unsigned l,const Race& actor,
               std::size_t w,unsigned count,float next):
        at(t),pilot(p),nav(n),leg(l),state(actor),window(w),remaining(count),transfer(next) {}
};

}
}
