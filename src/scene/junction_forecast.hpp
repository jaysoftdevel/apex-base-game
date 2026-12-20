#pragma once

#include "city_layout.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>

namespace relay::scene_detail {

// Place samples more closely around the car without reducing the look-ahead
// distance. Priorities use measured path distance, never sample indices.
inline constexpr float forecastStation(float reach,float fraction) {
    return reach*fraction*(.36f+.64f*fraction);
}

// Short, independent sight lines off the primary route. A left and a right
// turn are alternatives, not consecutive waypoints across the city block.
struct JunctionForecast {
    struct Exit {
        V3 origin,axis;
        float reach{},lead{};
    };
    static constexpr float missed=std::numeric_limits<float>::max();
    std::array<Exit,12> exits{};
    unsigned count{};
    V3 origin{};
    bool valid{};

    bool current(V3 car) const {
        return valid && rf::flatDistance(origin,car)<6.f && std::abs(origin.y-car.y)<2.f;
    }

    void reset(const CityLayout& city,V3 car,std::span<const V3> path) {
        count=0;
        valid=true;
        origin=car;
        std::array<const CityJunction*,3> visited{};
        unsigned visits=0;
        const auto inspect=[&](const CityJunction& node,V3 point,float travelled) {
            if (visits==visited.size() || node.streets.size()<2u ||
                std::find(visited.begin(),visited.end(),&node)!=visited.end()) return;
            const float distance=rf::flatDistance(point,node.position);
            if (distance>(path.empty()?96.f:82.f) || travelled+distance>270.f) return;
            visited[visits++]=&node;
            for (const auto index:node.streets) {
                if (count==exits.size()) break;
                const auto& road=city.streets()[index];
                const bool forward=&city.junctions()[road.junctions[0]]==&node;
                if (road.access!=CityStreet::AirportAccess::Public ||
                    (road.travelDirection() && forward!=(road.travelDirection()>0))) continue;
                // Even a short cross street opens a view beyond the next junction.
                // Aim down its first block and leave the distant skyline cheap.
                const float along=std::min(road.length,96.f);
                const V3 end=road.at(forward?along:road.length-along);
                const V3 delta=end-node.position;
                if (rf::flatDistance(end,node.position)<1.f) continue;
                const auto direction=rf::normalized(V3{delta.x,0.f,delta.z});
                if (!path.empty() && rf::dot(direction,car-node.position)>35.f) continue;
                const float length=std::clamp(road.length+115.f,190.f,330.f);
                exits[count++]={node.position,direction,length,travelled+distance+88.f};
            }
        };
        const auto sample=[&](V3 point,float travelled) {
            const auto paving=city.paving(point.x,point.z);
            // Never prepare a crossing street solely because the player is
            // travelling on an elevated freeway directly over it.
            if (paving.road>2.f || std::abs(point.y-paving.elevation)>2.6f) return;
            if (paving.junction) inspect(*paving.junction,point,travelled);
            if (paving.street) for (auto id:paving.street->junctions) inspect(city.junctions()[id],point,travelled);
        };
        sample(car,0.f);
        float travelled=0.f,last=0.f;
        for (std::size_t n=1;n<path.size() && visits<visited.size();++n) {
            travelled+=rf::flatDistance(path[n-1u],path[n]);
            if (travelled>245.f) break;
            if (travelled-last<44.f) continue;
            sample(path[n],travelled);
            last=travelled;
        }
    }

    float arrival(V3 center,V3 half) const {
        if (!count || std::abs(center.x-origin.x)>700.f+half.x || std::abs(center.z-origin.z)>700.f+half.z)
            return missed;
        float nearest=missed;
        for (unsigned n=0;n<count;++n) {
            const auto& e=exits[n];
            const V3 v=center-e.origin;
            const float side=std::abs(v.x*e.axis.z-v.z*e.axis.x);
            if (side>70.f+half.x*std::abs(e.axis.z)+half.z*std::abs(e.axis.x)) continue;
            const float depth=rf::dot(e.axis,v);
            const float extent=half.x*std::abs(e.axis.x)+half.z*std::abs(e.axis.z);
            if (depth+extent<0.f || depth-extent>e.reach) continue;
            nearest=std::min(nearest,e.lead+std::max(0.f,depth-extent));
        }
        return nearest;
    }
};

} // namespace relay::scene_detail
