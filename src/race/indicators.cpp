#include "lane_indicator.hpp"
#include "city_layout.hpp"
#include "vehicle.hpp"

#include <cmath>

namespace relay {
namespace {
int changingLane(const Vehicle& car,const CityStreet* routeStreet) {
    const auto velocity=car.state.velocity;
    if (velocity.x*velocity.x+velocity.z*velocity.z<25.f || std::abs(car.sideslip)>.16f || car.disabled()) return 0;
    const V3 up{0,1,0};
    const auto position=car.state.position;
    const auto& city=cityLayout();
    const auto heading=rf::transformVector(car.pose(1.f),{0,0,1});
    V3 axis{};
    float distance=1.e6f;
    if (const auto deck=city.highway().contact(position,.27f);deck && position.y-deck->height<1.6f) {
        const auto& road=city.highway().sections()[deck->section];
        axis=deck->direction;
        if (road.mainline()) {
            const float edge=std::abs(deck->offset)-Highway::innerLaneEdge;
            const auto at=road.at(deck->distance);
            for (unsigned lane=1;lane<=Highway::lanesPerDirection;++lane) {
                if (lane==Highway::lanesPerDirection && at.auxiliary(deck->offset)<2.f) break;
                distance=std::min(distance,std::abs(edge-float(lane)*Highway::laneWidth));
            }
        } else if (road.connector()) distance=std::abs(deck->offset);
    } else {
        const auto paving=city.paving(position.x,position.z);
        const auto* road=routeStreet?routeStreet:paving.street;
        if (!road || paving.junction || road->rampDirection || paving.road>.08f) return 0;
        const auto& street=*road;
        const auto [station,offset]=street.project(position);
        axis=street.heading(station,true);
        for (unsigned lane=0;lane<street.lanesPerDirection();++lane)
            distance=std::min(distance,std::abs(std::abs(offset)-float(lane)*street.laneWidth()));
    }
    if (rf::dot(axis,heading)<0.f) axis=axis*-1.f;
    if (rf::dot(axis,heading)<.86f) return 0;
    const float lateral=rf::dot(velocity,rf::cross(up,axis));
    if (std::abs(lateral)<.52f || distance>std::min(1.7f,.55f+std::abs(lateral)*.63f)) return 0;
    return lateral>0.f?1:-1;
}
}

void LaneIndicator::update(const Vehicle& car,float dt,const CityStreet* routeStreet) {
    phase+=dt;
    remaining=std::max(0.f,remaining-dt);
    sampleDelay-=dt;
    if (sampleDelay>0.f) return;
    sampleDelay=.07f;
    const int next=changingLane(car,routeStreet);
    if (next==0 || (remaining>0.f && side!=next)) return;
    if (remaining==0.f) phase=0.f;
    side=next;
    remaining=1.18f;
}

unsigned LaneIndicator::lit() const {
    return remaining>0.f && std::fmod(phase,.76f)<.41f?1u<<unsigned(side>0):0u;
}
} // namespace relay
