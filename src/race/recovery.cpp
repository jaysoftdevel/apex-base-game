#include "northstar.hpp"
#include "race.hpp"
#include "vehicle_clearance.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace relay {
namespace {
constexpr std::array searchOffsets{0.f,-8.f,8.f,-16.f,16.f,-28.f,28.f,-44.f,44.f,-62.f,62.f};

struct RecoveryPose {
    V3 ground,heading;
};

template<class Clear>
std::optional<RecoveryPose> motorwayRecovery(const Highway& highway,const HighwayContact& hit,V3 heading,
                                             std::span<const V3> route,Clear&& clear) {
    const auto& section=highway.sections()[hit.section];
    // A spin can put the car over the median. Choose the carriageway by travel,
    // then search only legal lanes on that side.
    float along=rf::dot(heading,hit.direction);
    // At an exit, the first route point can jump laterally to the exit lane.
    // Read the next local tangent before deciding which carriageway to use.
    for (std::size_t i=2;i<route.size() && i<=5u && std::abs(along)<.5f;++i) {
        auto leg=route[i]-route[i-1];
        leg.y=0.f;
        if (rf::dot(leg,leg)<.01f) continue;
        const float candidate=rf::dot(rf::normalized(leg),hit.direction);
        if (std::abs(candidate)>std::abs(along)) along=candidate;
    }
    const float side=std::abs(along)>.15f?(along<0.f?1.f:-1.f):std::copysign(1.f,hit.offset);
    const float direction=section.mainline()?Highway::travelSign(side):
        section.connector() && std::abs(along)>.15f?std::copysign(1.f,along):(section.entrance?1.f:-1.f);
    for (const float offset:searchOffsets) {
        const float station=hit.distance+offset*direction;
        if (!section.closed && (station<3.f || station>section.length()-3.f)) continue;
        const auto crossSection=section.atRouteDistance(station);
        const auto before=section.atRouteDistance(station-1.f).center;
        const auto after=section.atRouteDistance(station+1.f).center;
        const auto forward=rf::normalized(after-before)*direction;
        if (!section.mainline()) {
            const float lane=section.connector()?-direction*Highway::rampLaneWidth*.5f:0.f;
            const auto point=crossSection.at(lane);
            if (clear(point,forward,true)) return RecoveryPose{point,forward};
            continue;
        }
        std::array<unsigned,Highway::lanesPerDirection> lanes{0u,1u,2u};
        std::ranges::sort(lanes,[&](unsigned a,unsigned b) {
            return std::abs(Highway::laneCenter(a)-std::abs(hit.offset))<
                std::abs(Highway::laneCenter(b)-std::abs(hit.offset));
        });
        for (const auto lane:lanes) {
            const auto lateral=Highway::laneCenter(lane);
            if (lateral+Highway::rampClearance>std::abs(section.edge(crossSection,side))) continue;
            const auto point=crossSection.at(side*lateral);
            if (clear(point,forward,true)) return RecoveryPose{point,forward};
        }
    }
    return std::nullopt;
}

template<class Clear>
std::optional<RecoveryPose> streetRecovery(const CityLayout& city,V3 position,V3 heading,Clear&& clear) {
    if (northstar::reserved(position)) {
        // A reset on the enclosed course must stay inside the barriers. Follow
        // the nearest racing lane, preserving direction even on a reverse lap.
        std::optional<RecoveryPose> best;
        float score=std::numeric_limits<float>::max();
        for (auto r:northstar::routes) {
            const auto& route=northstar::path(r);
            for (std::size_t i=1;i<route.size();++i) {
                const auto p=route[i-1];
                const float distance=rf::flatDistance(p,position);
                if (distance>=score) continue;
                auto tangent=rf::normalized(route[i]-p);
                const float dot=rf::dot(tangent,heading);
                if (dot<0.f) tangent=tangent*(-1.f);
                const float cost=distance+5.f*(1.f-std::min(1.f,std::abs(dot)));
                if (cost>=score || !clear(p,tangent)) continue;
                best=RecoveryPose{p,tangent};
                score=cost;
            }
        }
        if (best) return best;
    }
    const auto [anchor,preferred]=city.recoveryPoint(position,heading);
    const auto nearest=city.nearestRoad(anchor,true);
    const auto& streets=city.streets();
    const auto& junctions=city.junctions();
    const auto check=[&](const CityStreet& road) -> std::optional<RecoveryPose> {
        if (road.access!=CityStreet::AirportAccess::Public) return std::nullopt;
        const auto projected=road.project(position);
        const bool forward=road.travelDirection()?road.travelDirection()>0:rf::dot(road.heading(projected.along,true),preferred)>=0.f;
        const float start=junctions[road.junctions[0]].radius+3.8f;
        const float finish=road.length-junctions[road.junctions[1]].radius-3.8f;
        if (start>finish) return std::nullopt;
        const float station=std::clamp(projected.along,start,finish);
        for (const float shift:searchOffsets) {
            const float along=station+(forward?shift:-shift);
            if (along<start || along>finish) continue;
            for (unsigned lane=0;lane<road.lanesPerDirection();++lane) {
                auto point=road.at(along,road.laneCenter(forward,lane));
                if (rf::flatDistance(point,anchor)>105.f) continue;
                point.y=city.elevation(point.x,point.z);
                if (point.y<CityLayout::waterLevel+.48f && city.waterAt(point.x,point.z)) continue;
                const auto tangent=road.heading(along,forward);
                if (clear(point,tangent)) return RecoveryPose{point,tangent};
            }
        }
        return std::nullopt;
    };
    if (const auto pose=check(streets[nearest.street])) return pose;
    for (const auto node:streets[nearest.street].junctions)
        for (const auto next:junctions[node].streets)
            if (next!=nearest.street)
                if (const auto pose=check(streets[next])) return pose;
    return std::nullopt;
}
}

void Race::rememberHeading() {
    const auto& car=racers.front().vehicle;
    const auto pose=car.pose(1.f);
    auto nose=rf::transformVector(pose,{0,0,1});
    auto motion=car.state.velocity;
    nose.y=motion.y=0.f;
    // A slide, tumble, short reverse or impact must not overwrite the approach.
    if (rf::dot(motion,motion)<4.f || rf::transformVector(pose,{0,1,0}).y<.65f ||
        std::abs(car.state.angularVelocity.y)>1.65f) return;
    if (rf::dot(rf::normalized(motion),rf::normalized(nose))>.78f)
        lastDrivingHeading_=rf::normalized(motion);
}

V3 Race::recoveryHeading(std::span<const V3> route) const {
    const auto& car=racers.front().vehicle;
    auto heading=lastDrivingHeading_;
    if (rf::dot(heading,heading)<.5f) {
        heading=rf::transformVector(car.pose(1.f),{0,0,1});
        heading=rf::normalized({heading.x,0.f,heading.z});
    }
    // The first directed leg follows actual bends and ramps. A straight line
    // to the destination would point across medians and hairpins.
    for (std::size_t i=1;i<route.size();++i) {
        auto leg=route[i]-route[i-1];
        leg.y=0.f;
        if (rf::dot(leg,leg)<.01f) continue;
        heading=rf::normalized(leg);
        break;
    }
    return heading;
}

bool Race::resetPlayer(ResetMode mode,std::span<const V3> route) {
    auto& player=racers.front();
    auto& car=player.vehicle;
    if (!freeDrive_ && (finished_ || player.progress.done() || countdown_>0.f)) return false;

    const auto heading=recoveryHeading(route);
    RecoveryProbe probe(world_,car);
    const auto clear=[&](V3 ground,V3 tangent,bool graded=false) {
        const auto forward=rf::normalized(V3{tangent.x,0.f,tangent.z});
        auto extent=probe.halfExtent();
        if (graded) extent.y+=extent.z*std::abs(tangent.y);
        return probe.clear(ground,graded?tangent:forward,graded) &&
            roadsideSpawnClear(probe.center(ground),extent,forward);
    };
    const auto service=[&] {
        if (mode!=ResetMode::Service || !freeDrive_ || persistentCondition_) return;
        car.damage={};
        car.bodyDirt=car.bodyWetness=0.f;
        for (auto& wheel:car.wheels) wheel.soil=0.f;
        if (!openWorld_) car.fuel=std::max(car.fuel,car.spec().tank*.45f);
        else if (car.fuel<=.001f) car.fuel=2.f;
        car.nitrousKg=car.setup.nitrousCapacity;
    };
    if (openWorld_) {
        const auto& city=cityLayout();
        const auto position=car.state.position;
        const auto deck=city.highway().contact(position);
        const bool onDeck=deck && position.y-deck->height<=3.5f;
        const auto safe=onDeck?motorwayRecovery(city.highway(),*deck,heading,route,clear):
            streetRecovery(city,position,heading,clear);
        if (!safe) return false;
        service();
        setArrivalHeading(safe->heading);
        car.place(world_,safe->ground,safe->heading);
        if (onDeck && std::abs(safe->heading.y)>.001f) {
            auto state=car.state;
            state.rotation=RecoveryProbe::roadRotation(safe->heading);
            car.restoreMotion(world_,state);
        }
        car.settleWheelContacts(terrain());
        player.input={};
        ++player.recoveries;
        return true;
    }

    // Keep racing resets behind the player's validated distance and next checkpoint.
    const float retreat=freeDrive_?player.progress.projection.s-3.f:
        std::min(player.progress.distance-5.f,track.gateDistance(player.progress.passed)-7.f);
    const float margin=std::min(4.1f,std::max(0.f,track.halfWidth()-car.spec().width*.5f-1.f));
    for (const float shift:{0.f,6.f,12.f,18.f,26.f,36.f}) {
        const float station=retreat-shift;
        const float side=freeDrive_?std::clamp(player.gridLane,-margin,margin):0.f;
        for (const float lane:{side,std::min(2.35f,margin),-std::min(2.35f,margin),margin,-margin}) {
            const auto tangent=track.at(station).tangent;
            const float sign=freeDrive_ && rf::dot(tangent,heading)<0.f?-1.f:1.f;
            if (!clear(track.lane(station,lane),tangent*sign)) continue;
            service();
            lastDrivingHeading_=tangent*sign;
            placeReset(player,station,lane,sign);
            return true;
        }
    }
    return false;
}
}
