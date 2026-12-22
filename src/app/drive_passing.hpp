#pragma once
#include "drive_route.hpp"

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
    std::array<PassLane,5> choices{};
    unsigned count{};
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
        const auto inner=highway.contact(p.position+inward*(2.f*Highway::laneWidth),.4f);
        if (inner && highway.sections()[inner->section].mainline()) {
            const auto& host=highway.sections()[inner->section];
            const auto station=host.at(inner->distance);
            const float offset=rf::dot(p.position-station.center,station.right);
            const float side=std::copysign(1.f,offset);
            const auto point=station.at(offset);
            if (std::abs(offset)>Highway::outerLaneEdge && station.auxiliary(side)>0.f &&
                std::abs(offset)<std::abs(host.edge(station,side))-1.4f &&
                std::abs(point.y-p.position.y)<.42f && rf::flatDistance(point,p.position)<.70f &&
                rf::dot(inner->direction,p.heading)*Highway::travelSign(side)>.99f) {
                deck=inner;
                deck->offset=offset;
                deck->height=point.y;
            }
        }
    }
    if (deck && std::abs(deck->height-p.position.y)<1.2f) {
        const auto& road=city.highway().sections()[deck->section];
        const float side=std::copysign(1.f,deck->offset);
        const float sign=Highway::travelSign(side);
        // The two lanes of a directional connector share a deck. Its
        // centreline is a lane divider, not a second carriageway.
        if (road.connector() && road.lanes()==2u) {
            if (rf::dot(p.heading,deck->direction)<.97f ||
                std::abs(std::abs(deck->offset)-Highway::rampLaneWidth*.5f)>.5f) return {};
            r.road=&road;
            r.add(-side*Highway::rampLaneWidth,PassKind::Regular);
            return r;
        }
        if (!road.mainline() || rf::dot(p.heading,deck->direction)*sign<.97f) return {};
        const float d=std::abs(deck->offset);
        constexpr float outer=Highway::laneCenter(Highway::lanesPerDirection-1u);
        if (d>outer+.52f) {
            const auto station=road.at(deck->distance);
            const float width=station.auxiliary(side);
            const float inner=Highway::outerLaneEdge+Highway::auxiliaryBuffer(width);
            const float edge=inner+width;
            if (width<=0.f || d>edge+.30f) return {};
            r.toThrough=d-outer;
            // A pair of collector lanes merges into the two outer through
            // lanes. Follow the left parallel path along the entire taper.
            // Never offer a right move toward an exit island or shoulder.
            const float shift=Highway::laneWidth;
            const float paired=Highway::connectorLaneCenter+Highway::rampLaneWidth*.5f;
            const bool pair=width>=2.f*Highway::auxiliaryLaneWidth-.1f && std::abs(d-paired)<1.02f;
            const bool taper=width<2.f*Highway::auxiliaryLaneWidth &&
                std::abs(d-rf::mix(outer,paired,width/(2.f*Highway::auxiliaryLaneWidth)))<1.16f;
            if ((pair || taper) && d-shift>Highway::innerLaneEdge+1.4f && d-shift<edge-1.4f) {
                r.road=&road;
                r.add(shift,PassKind::Regular);
            } else if (width>=Highway::auxiliaryLaneWidth-.01f &&
                       std::abs(d-Highway::auxiliaryLaneCenter)<.42f) {
                r.road=&road;
                r.add(Highway::auxiliaryLaneCenter-outer,PassKind::Regular);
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
        if (base==int(Highway::lanesPerDirection)-1 &&
            road.at(deck->distance).auxiliary(side)>=Highway::auxiliaryLaneWidth-.01f) {
            for (const auto& branch:city.highway().sections()) {
                if (!branch.hasDeparture()) continue;
                if ((branch.connector()?branch.sourceHighway:branch.mergeHighway)!=deck->section ||
                    (branch.connector()?branch.sourceMergeSide:branch.mergeSide)!=side) continue;
                const float end=branch.connector()?branch.sourceMergeDistance:branch.mergeDistance;
                float remaining=(end-deck->distance)*sign;
                if (road.ring()) remaining=road.station(remaining);
                if (remaining>30.f && remaining<Highway::accelerationLength(deck->section)) {
                    r.add(Highway::laneCenter(unsigned(base))-Highway::auxiliaryLaneCenter,PassKind::Turn);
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
    if (base==0 && !road.dividedParkway() && !road.airportAccess && road.kind!=StreetKind::Bridge)
        r.add(w,PassKind::Opposing);
    return r;
}

// Coordinates in the local route frame. Sweep the entire interval, including
// the lane in between two motorway lanes, with vehicle-size margins.
struct PassTraffic {
    float s,x,v,drift,length,width;
    unsigned id;
    bool aligned,opposite;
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
