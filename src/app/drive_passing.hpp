#pragma once
#include "drive_route.hpp"
#include <limits>

namespace relay::app::drive {

// Positive offsets are to the driver's left. The guide always owns its
// original route, even while borrowing a lane on another side of the road.
enum class PassKind { Regular, Multiple, Opposing, Turn };
struct PassLane {
    float shift{};
    PassKind kind{};
};
struct PassRoad {
    const void* road{};
    // A six-lane avenue can offer two other through lanes and all
    // three opposing lanes. A three-lane collector and its host also fit.
    std::array<PassLane,2*Highway::lanesPerDirection> choices{};
    unsigned count{};
    bool parallelConnector{},divided{};
    float toThrough{}; // distance left to the outside mainline lane
    void add(float shift,PassKind kind) { choices[count++]={shift,kind}; }
    bool supports(PassLane lane) const {
        for (unsigned i=0;i<count;++i) {
            if (std::abs(choices[i].shift-lane.shift)>.24f) continue;
            if (choices[i].kind==lane.kind ||
                (lane.kind==PassKind::Turn && choices[i].kind==PassKind::Regular)) return true;
        }
        return false;
    }
};

inline PassRoad passRoad(const Pose& p) {
    PassRoad r;
    const auto& city=cityLayout();
    const auto& highway=city.highway();
    auto deck=highway.contact(p.position,.4f);
    // A ramp mouth and its host can share the same triangles. Query a
    // through lane to disambiguate, then project back to the original point.
    if (deck && !highway.sections()[deck->section].mainline()) {
        const auto inward=rf::normalized(rf::cross(V3{0,1,0},p.heading));
        const float reach=float(std::max(2u,highway.sections()[deck->section].lanes()))*Highway::laneWidth;
        const auto inner=highway.contact(p.position+inward*reach,.4f);
        if (inner && highway.sections()[inner->section].mainline()) {
            const auto& host=highway.sections()[inner->section];
            // The inward probe also moves along the road while the guide
            // crosses a taper. Project back in the host frame so an
            // overlapping branch cannot steal the selected lane mid-pass.
            const auto hit=host.at(inner->distance);
            const float along=rf::dot(p.position-hit.center,inner->direction);
            const auto station=host.atRouteDistance(inner->distance+along);
            const float offset=rf::dot(p.position-station.center,station.right);
            const float side=std::copysign(1.f,offset);
            const auto point=station.at(offset);
            if (std::abs(offset)>Highway::outerLaneEdge && station.auxiliary(side)>0.f &&
                std::abs(offset)<std::abs(host.edge(station,side))-1.4f &&
                std::abs(point.y-p.position.y)<.42f && rf::flatDistance(point,p.position)<.70f &&
                rf::dot(inner->direction,p.heading)*Highway::travelSign(side)>.99f) {
                deck=inner;
                deck->distance=station.distance;
                deck->offset=offset;
                deck->height=point.y;
            }
        }
    }
    if (deck && std::abs(deck->height-p.position.y)<1.2f) {
        const auto& road=city.highway().sections()[deck->section];
        const float side=std::copysign(1.f,deck->offset);
        const float sign=Highway::travelSign(side);
        // A directional connector has one carriageway. On the M45 the
        // centreline runs down the middle lane, with no central barrier.
        if (road.connector()) {
            const float base=road.nearestLinkLane(deck->offset);
            if (rf::dot(p.heading,deck->direction)<.97f || std::abs(deck->offset-base)>.5f) return {};
            r.road=&road;
            r.parallelConnector=true;
            for (int delta:{1,-1,2,-2}) {
                const float shift=float(delta)*Highway::rampLaneWidth;
                if (std::abs(base+shift)>road.outerLinkLane()+.01f) continue;
                r.add(shift,std::abs(delta)>1?PassKind::Multiple:PassKind::Regular);
            }
            return r;
        }
        if (!road.mainline() || rf::dot(p.heading,deck->direction)*sign<.97f) return {};
        r.divided=true;
        const float d=std::abs(deck->offset);
        constexpr float outer=Highway::laneCenter(Highway::lanesPerDirection-1u);
        if (d>outer+.52f) {
            const auto station=road.at(deck->distance);
            const float width=station.auxiliary(side);
            const float inner=Highway::outerLaneEdge+Highway::auxiliaryBuffer(width);
            const float edge=inner+width;
            if (width<=0.f || d>edge+.30f) return {};
            r.toThrough=d-outer;
            // The outer collector runs parallel to its inward neighbours
            // along the taper. Never offer a right move toward an island.
            constexpr float w=Highway::auxiliaryLaneWidth;
            bool parallel=false;
            unsigned centred=0;
            for (unsigned n=1;n<=Highway::lanesPerDirection;++n) {
                const float centre=Highway::auxiliaryLaneCenter+float(n-1u)*w;
                const float full=float(n)*w;
                if (width>=full-.01f && std::abs(d-centre)<.04f) centred=n;
                if (n==1u) continue;
                if (width>=full-.1f && std::abs(d-centre)<1.02f) parallel=true;
                if (width<full && std::abs(d-rf::mix(outer,centre,width/full))<1.16f) parallel=true;
            }
            if (parallel && d-w>Highway::innerLaneEdge+1.4f && d-w<edge-1.4f) {
                r.road=&road;
                r.add(w,PassKind::Regular);
            } else if (width>=w-.01f && std::abs(d-Highway::auxiliaryLaneCenter)<.42f) {
                r.road=&road;
                r.add(Highway::auxiliaryLaneCenter-outer,PassKind::Regular);
            }
            // A second pass on top of a changing guide would stop between
            // lanes. Additional candidates require a full, centred collector.
            if (r.count && centred) {
                for (unsigned i=2u;i<centred;++i) r.add(float(i)*w,PassKind::Multiple);
                for (unsigned i=Highway::lanesPerDirection;i>0;--i) {
                    const float x=d-Highway::laneCenter(i-1);
                    if (x>r.choices[0].shift+2.8f) r.add(x,PassKind::Multiple);
                }
            }
            return r;
        }
        const int base=int(std::round((d-Highway::laneCenter(0))/Highway::laneWidth));
        if (base<0 || base>=int(Highway::lanesPerDirection) ||
            std::abs(d-Highway::laneCenter(unsigned(base)))>.52f) return {};
        r.road=&road;
        for (int delta:{1,-1,2,-2}) {
            if (base-delta<0 || base-delta>=int(Highway::lanesPerDirection)) continue;
            r.add(float(delta)*Highway::laneWidth,std::abs(delta)>1?PassKind::Multiple:PassKind::Regular);
        }
        // Only a full-width exit pocket counts. A shoulder, a tapered gore
        // and the on-ramp acceleration lane are never passing candidates.
        const float auxiliary=road.at(deck->distance).auxiliary(side);
        if (auxiliary>=Highway::auxiliaryLaneWidth-.01f) {
            for (const auto& branch:city.highway().sections()) {
                if (!branch.hasDeparture()) continue;
                if ((branch.connector()?branch.sourceHighway:branch.mergeHighway)!=deck->section ||
                    (branch.connector()?branch.sourceMergeSide:branch.mergeSide)!=side) continue;
                const float end=branch.connector()?branch.sourceMergeDistance:branch.mergeDistance;
                float remaining=(end-deck->distance)*sign;
                if (road.ring()) remaining=road.station(remaining);
                if (remaining>30.f && remaining<Highway::accelerationLength(deck->section)) {
                    const float first=Highway::laneCenter(unsigned(base))-Highway::auxiliaryLaneCenter;
                    for (unsigned i=0;i<branch.lanes();++i) {
                        if (auxiliary<float(i+1u)*Highway::auxiliaryLaneWidth-.01f) break;
                        r.add(first-float(i)*Highway::auxiliaryLaneWidth,PassKind::Turn);
                    }
                    break;
                }
            }
        }
        return r;
    }
    const auto ref=city.nearestRoad(p.position,true);
    const auto& road=city.streets()[ref.street];
    const auto q=road.project(p.position);
    const float w=road.laneWidth();
    const bool forward=q.offset>0.f;
    const int base=int(std::round(std::abs(q.offset)/w-.5f));
    if (road.travelDirection() || road.circuit!=CircuitSection::None || w<2.88f ||
        road.access!=CityStreet::AirportAccess::Public || base<0 || base>=int(road.lanesPerDirection()) ||
        std::abs(q.offset-road.laneCenter(forward,unsigned(base)))>.45f ||
        std::abs(city.streetElevation(road,q.along,q.offset)-p.position.y)>1.2f ||
        rf::dot(p.heading,road.heading(q.along,forward))<.975f ||
        q.along<city.junctions()[road.junctions[0]].radius+8.f ||
        road.length-q.along<city.junctions()[road.junctions[1]].radius+8.f) return {};
    r.road=&road;
    const auto& mark=city.roadMarkings(ref.street,!forward);
    for (int delta:{1,-1,2,-2}) {
        const int lane=base-delta;
        if (lane<0 || lane>=int(road.lanesPerDirection())) continue;
        const unsigned arrows=mark.movements[unsigned(lane)];
        const auto kind=arrows && !(arrows&2u)?PassKind::Turn:
            std::abs(delta)>1?PassKind::Multiple:PassKind::Regular;
        r.add(float(delta)*w,kind);
    }
    // Cross only painted centrelines. Measure from the actual route
    // lane, including any intervening lanes in BOTH directions.
    if (!road.dividedParkway() && !road.airportAccess && road.kind!=StreetKind::Bridge)
        for (unsigned i=0;i<road.lanesPerDirection();++i)
            r.add((float(base)+1.f+float(i))*w,PassKind::Opposing);
    return r;
}

// A route can change lane underneath a pending pass. Project the nearby
// mainline centre segments into the guide frame, even where an overlapping
// ramp wins the deck-height query. Keep emergency openings reserved, too.
// The swept box encloses every orientation about the car's mass origin
// until the next guidance step, including the front and rear overhangs.
inline float medianLimit(const Pose& path,const CarSpec& car,float advance) {
    const auto& highway=cityLayout().highway();
    const auto left=rf::normalized(rf::cross(V3{0,1,0},path.heading));
    const auto forward=rf::cross(left,V3{0,1,0});
    const float radius=std::hypot(.5f*car.width,.5f*car.length+std::abs(car.massCenter()));
    const float reserve=radius+Highway::medianHalfWidth+.45f;
    float limit=std::numeric_limits<float>::infinity();
    const float reach=advance+reserve;
    const V3 extent{reach,0,reach};
    for (const auto [road,from]:highway.nearby(path.position-extent,path.position+extent)) {
        const auto& section=highway.sections()[road];
        if (!section.mainline()) continue;
        auto a=section.stations[from].center-path.position;
        auto b=section.stations[from+1].center-path.position;
        float start=rf::dot(a,forward),end=rf::dot(b,forward);
        if (start>end) {
            std::swap(start,end);
            std::swap(a,b);
        }
        if (start>advance+reserve || end< -reserve) continue;
        const float span=std::max(.0001f,end-start);
        const auto first=rf::mix(a,b,rf::clamp((-reserve-start)/span));
        const auto last=rf::mix(a,b,rf::clamp((advance+reserve-start)/span));
        if (std::min(first.y,last.y)>2.f || std::max(first.y,last.y)< -2.f) continue;
        const float x=rf::dot(first,left),y=rf::dot(last,left);
        if (std::max(x,y)<=0.f) continue;
        limit=std::min(limit,std::max(0.f,std::min(x,y)-reserve));
    }
    return limit;
}

// Coordinates in the local route frame. Sweep the entire interval, including
// the lane in between two motorway lanes, with vehicle-size margins.
struct PassTraffic {
    float s,x,v,drift,length,width;
    unsigned id;
    bool aligned,opposite;
    // Simultaneous longitudinal and lateral overlap within one segment of
    // the planned trajectory. x0 and x1 are positions at t0 and t1.
    bool crosses(float x0,float x1,float s0,float s1,float t0,float t1,float extra) const {
        const float dt=t1-t0;
        const float lateral=(x1-x0)/dt;
        const float longitudinal=(s1-s0)/dt;
        auto relative=*this;
        relative.x+=lateral*t0-x0;
        relative.drift-=lateral;
        relative.s+=longitudinal*t0-s0;
        return relative.intersects(0.f,0.f,t0,t1,longitudinal,extra);
    }
    bool intersects(float lo,float hi,float t0,float t1,float speed,float extra) const {
        const auto clip=[&](float start,float rate,float a,float b) {
            if (std::abs(rate)<.001f) return start>=a && start<=b;
            const float p=(a-start)/rate,q=(b-start)/rate;
            t0=std::max(t0,std::min(p,q));
            t1=std::min(t1,std::max(p,q));
            return t0<=t1;
        };
        return clip(x,drift,lo-width,hi+width) &&
               clip(s,v-speed,-length-extra,length+extra);
    }
};
}
