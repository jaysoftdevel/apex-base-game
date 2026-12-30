#pragma once

#include "city_layout.hpp"
#include "map_district.hpp"
#include "northstar.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace relay::hud_detail {

class MinimapLocation {
public:
    struct Labels {
        std::string_view road,district;
        Color ink;
    };
    void reset() { *this=MinimapLocation{}; }

    Labels update(const CityLayout& city,V3 position,V3 forward,bool open,std::string_view track) {
        // Fast travel, recovery to another deck and benchmark seeks must
        // discard both the visible name and any partly confirmed change.
        if (ready_ && (open!=open_ || rf::flatDistance(last_,position)>45.f ||
                       std::abs(last_.y-position.y)>6.f)) reset();
        last_=position;
        open_=open;
        const auto local=district_.update(position);
        // Keep a small margin on both sides of special venue boundaries.
        park_=open && northstar::reserved(position,ready_?(park_?6.f:-6.f):0.f);
        airport_=open && airport::contains(position,ready_?(airport_?6.f:-6.f):0.f);
        const auto place=park_?"NORTHSTAR MOTOR PARK":airport_?"GLASSPORT AIRPORT":local;
        bool motorway=false;
        auto name=track;
        if (open) {
            const auto link=city.highway().contact(position);
            // Highway::contact also finds decks far below a surface road.
            if (link && position.y-link->height<=3.f) {
                const auto& road=city.highway().sections()[link->section];
                name=(road.mainline() || road.stadiumBranch())?road.name:"Highway";
                motorway=true;
            } else if (park_) {
                name=northstar::parkingEdge(position)<=0.f?"P1 Visitor Parking":
                    position.x>=northstar::origin.x+390.f?"Main Gate":"Paddock";
                for (auto route:northstar::routes) if (northstar::edge(position,route)<=0.f) {
                    name=northstar::routeNames[unsigned(route)];
                    break;
                }
            } else {
                const auto& street=streetAt(city,position,forward);
                motorway=street.rampDirection!=0;
                name=motorway?"Highway":street.name;
            }
        }
        // Confirm by displacement, not frame count or seconds. Standing
        // at the stop line, braking and camera rotation cannot commit a turn.
        if (!ready_ || !open || name==road_) {
            road_=name;
            motorway_=motorway;
            pending_={};
        } else if (name!=pending_) {
            pending_=name;
            first_=position;
        } else if (rf::flatDistance(first_,position)>=(motorway || motorway_?14.f:6.f)) {
            road_=name;
            motorway_=motorway;
            pending_={};
        }
        ready_=true;
        return {road_,place,district_.current().ink};
    }

private:
    const CityStreet& streetAt(const CityLayout& city,V3 p,V3 forward) const {
        const auto nearest=city.nearestRoad(p);
        const auto& street=city.streets()[nearest.street];
        auto best=&street;
        const auto heading=rf::normalized({forward.x,0.f,forward.z});
        // Only inspect other approaches where street footprints meet.
        // Absolute alignment gives the same answer when reversing.
        const auto score=[&](const CityStreet& r,float along) {
            const float distance=rf::flatDistance(p,r.at(along));
            const float alignment=std::abs(rf::dot(heading,r.heading(along,true)));
            return distance+std::max(0.f,distance-r.halfWidth)*2.f+
                (1.f-alignment)*12.f-(r.name==road_?2.f:0.f);
        };
        float lowest=score(street,nearest.along);
        for (auto node:street.junctions) {
            if (node>=city.junctions().size()) continue;
            const auto& j=city.junctions()[node];
            if (rf::flatDistance(p,j.position)>j.radius+15.f) continue;
            for (auto id:j.streets) {
                if (id>=city.streets().size()) continue;
                if (id==nearest.street) continue;
                const auto& approach=city.streets()[id];
                const auto along=std::clamp(approach.project(p).along,0.f,approach.length);
                const float rank=score(approach,along);
                if (rank<lowest) { lowest=rank; best=&approach; }
            }
        }
        return *best;
    }
    MinimapDistrict district_;
    V3 last_{},first_{};
    std::string_view road_,pending_;
    bool ready_{},open_{},park_{},airport_{},motorway_{};
};
} // namespace relay::hud_detail
