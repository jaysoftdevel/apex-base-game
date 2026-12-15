#include "race.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace relay {
namespace {
constexpr V3 up{0.f,1.f,0.f};
constexpr std::array searchOffsets{0.f,-8.f,8.f,-16.f,16.f,-28.f,28.f,-44.f,44.f,-62.f,62.f};

struct RecoveryPose {
    V3 ground,heading;
};

// Use the full upright vehicle envelope with traffic clearance. A transient
// sensor supplies an oriented box for the existing Jolt cast on either platform.
class RecoveryProbe {
public:
    RecoveryProbe(jsd::PhysicsWorld& world,const Vehicle& car) : world_(world),player_(car.body) {
        const auto& spec=car.spec();
        const float ride=spec.ride+car.setup.rideOffset+.025f;
        const float bottom=std::clamp(ride-spec.halfHeight,.065f,.13f);
        const float top=std::max(spec.height+.08f,ride+spec.halfHeight);
        height_=(top+bottom)*.5f;
        half_={spec.width*.5f+.76f,(top-bottom)*.5f,spec.length*.5f+1.18f};
        body_=world_.box({.position={0.f,-35.f,0.f},.halfExtent=half_,.rotation={},.sensor=true,
            .motion=jsd::MotionType::Kinematic});
    }
    ~RecoveryProbe() { world_.remove(body_); }
    RecoveryProbe(const RecoveryProbe&)=delete;
    RecoveryProbe& operator=(const RecoveryProbe&)=delete;

    V3 center(V3 ground) const { return ground+up*height_; }
    V3 halfExtent() const { return half_; }
    bool clear(V3 ground,V3 forward) {
        const float yaw=std::atan2(forward.x,forward.z)*.5f;
        const auto origin=center(ground);
        const jsd::QueryFilter filter{.ignore=player_};
        // A ray starting inside a solid also catches a candidate fully enclosed
        // by a convex object, where a short cast can miss the object's boundary.
        if (world_.rayCast(origin,origin+up*.16f,filter)) return false;
        world_.teleport(body_,origin,{0.f,std::sin(yaw),0.f,std::cos(yaw)});
        return !world_.sweep(body_,forward*.28f-up*.025f,filter) &&
               !world_.sweep(body_,forward*-.22f+up*.015f,filter);
    }

private:
    jsd::PhysicsWorld& world_;
    jsd::Body player_,body_;
    V3 half_;
    float height_{};
};

template<class Clear>
std::optional<RecoveryPose> motorwayRecovery(const Highway& highway,const HighwayContact& hit,V3 heading,Clear&& clear) {
    const auto& section=highway.sections()[hit.section];
    const float side=std::abs(hit.offset)>1.f?std::copysign(1.f,hit.offset):
        rf::dot(heading,hit.direction)<0.f?1.f:-1.f;
    const float direction=section.mainline()?Highway::travelSign(side):(section.entrance?1.f:-1.f);
    for (const float offset:searchOffsets) {
        const float station=hit.distance+offset*direction;
        if (!section.closed && (station<3.f || station>section.length()-3.f)) continue;
        const auto crossSection=section.atRouteDistance(station);
        const auto before=section.atRouteDistance(station-1.f).center;
        const auto after=section.atRouteDistance(station+1.f).center;
        const auto forward=rf::normalized(V3{after.x-before.x,0.f,after.z-before.z})*direction;
        if (!section.mainline()) {
            const float lane=section.connector()?std::copysign(Highway::rampLaneWidth*.5f,hit.offset):0.f;
            const auto point=crossSection.at(lane);
            if (clear(point,forward)) return RecoveryPose{point,forward};
            if (section.connector() && clear(crossSection.at(-lane),forward))
                return RecoveryPose{crossSection.at(-lane),forward};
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
            if (clear(point,forward)) return RecoveryPose{point,forward};
        }
    }
    return std::nullopt;
}

template<class Clear>
std::optional<RecoveryPose> streetRecovery(const CityLayout& city,V3 position,V3 heading,Clear&& clear) {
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

bool Race::resetPlayer() {
    auto& player=racers.front();
    auto& car=player.vehicle;
    if (!freeDrive_ && (finished_ || player.progress.done() || countdown_>0.f)) return false;

    RecoveryProbe probe(world_,car);
    const auto clear=[&](V3 ground,V3 heading) {
        const auto forward=rf::normalized(V3{heading.x,0.f,heading.z});
        return probe.clear(ground,forward) && roadsideSpawnClear(probe.center(ground),probe.halfExtent(),forward);
    };
    const auto service=[&] {
        if (!freeDrive_ || persistentCondition_) return;
        car.damage={};
        car.bodyDirt=car.bodyWetness=0.f;
        for (auto& wheel:car.wheels) wheel.soil=0.f;
        if (!openWorld_) car.fuel=car.spec().tank*.45f;
        else if (car.fuel<=.001f) car.fuel=2.f;
        car.nitrousKg=car.setup.nitrousCapacity;
    };
    if (openWorld_) {
        const auto& city=cityLayout();
        const auto heading=rf::transformVector(car.pose(1.f),{0.f,0.f,1.f});
        const auto position=car.state.position;
        const auto deck=city.highway().contact(position);
        const auto safe=(deck && position.y-deck->height<=3.5f)?
            motorwayRecovery(city.highway(),*deck,heading,clear):streetRecovery(city,position,heading,clear);
        if (!safe) return false;
        service();
        car.place(world_,safe->ground,safe->heading);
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
            if (!clear(track.lane(station,lane),track.at(station).tangent)) continue;
            service();
            placeReset(player,station,lane);
            return true;
        }
    }
    return false;
}
}
