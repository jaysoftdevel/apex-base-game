#pragma once
#include "open_world.hpp"
#include "navigation.hpp"
#include "navigation/road_routes.hpp"
#include "northstar.hpp"
#include "city/southern_ridge.hpp"

namespace relay::test {

inline void regionalRoads(void (*check)(bool,const char*)) {
    using namespace northstar;
    const auto& city=cityLayout();
    check(std::abs(city.elevation(southern::summitX,southern::summitZ)-258.f)<.1f &&
        city.elevation(southern::signX,southern::signZ)>165.f,"The southwest crest or the sign shelf lost elevation");
    float highest=0.f;
    for (float x=-4500.f;x<=4500.f;x+=35.f)
        for (float z=-4500.f;z<=4500.f;z+=35.f)
            highest=std::max(highest,city.elevation(x,z));
    check(highest>245.f && highest<259.f,"The southwest peak must dominate the horizon");
    for (auto r:routes) {
        const auto& samples=path(r);
        check(samples.size()>5,"Empty Northstar path");
        float length=0.f;
        for (unsigned i=0;i<samples.size();++i) {
            const auto p=samples[i];
            if (i) {
                const float step=rf::flatDistance(samples[i-1],p);
                check(step>.001f && step<5.f,"A raceway sample is degenerate or disconnected");
                length+=step;
            }
            check(!airport::contains(p,12.f) && !city.waterAt(p.x,p.z) && reserved(p),
                  "The motor park has crossed the airport or run outside the site");
            const auto hit=city.ground(p.x,p.z,true);
            check(hit.material.surface==Surface::Asphalt && std::abs(hit.height-origin.y)<.06f &&
                  hit.normal.y>.99f,"Northstar asphalt has lost tire contact");
        }
        if (r==Route::Oval) {
            check(rf::flatDistance(samples.front(),samples.back())<.01f &&
                std::abs(length-(360.f+520.f*rf::pi))<.5f,"The Northstar oval no longer closes");
        } else {
            check(edge(samples.back(),Route::Oval)<-9.f,"A raceway lane fails to merge onto the oval");
            if (r!=Route::Access)
                check(edge(samples.front(),Route::Oval)<-9.f,"A raceway turnoff is disconnected");
        }
    }
    const auto gate=path(Route::Access).front();
    const auto road=city.nearestRoad(gate,true);
    check(city.streets()[road.street].name==gateName && rf::flatDistance(city.roadPosition(road),gate)<3.f,
        "Motor park entrance is disconnected from the access road");

    const auto airportEnd=city.airportArrival();
    const auto& roads=city.streets();
    const auto& trunk=roads[airportEnd.street];
    const auto terminal=city.roadPosition(airportEnd);
    check(terminal.x>0 && terminal.z>0 && gate.x<0 && gate.z>0,
          "The physical destinations must be northwest and northeast respectively");
    for (auto r:routes) for (auto p:path(r))
        check(p.x<0 && p.z>0,"A Northstar surface left the northeast district");
    check(trunk.airportExpress && trunk.name==airport::parkwayName,"Airport arrival left the M3");
    for (bool reverse:{false,true}) {
        const auto start=reverse?road:airportEnd,finish=reverse?airportEnd:road;
        const auto target=city.roadPosition(finish);
        Navigation nav;
        nav.select(city,city.roadPosition(start),Waypoint{roads[finish.street].name,finish,target});
        check(!nav.unavailable() && !nav.plannedPath().empty() &&
              rf::flatDistance(nav.plannedPath().back(),target)<3.f,"Public navigation failed between airport and circuit");
    }
    // A motorway must end at the venue. Local circulation can remain open.
    for (const auto& arm:roads) {
        if (arm.airportExpress)
            check(arm.name==airport::parkwayName,"The M3 wraps around the airport");
        if (arm.name==loop || arm.name=="Airport Perimeter Road" ||
            arm.name=="Airport South Bypass" || arm.name=="Airport West Bypass")
            check(!arm.airportExpress && !arm.northstarDirection && !arm.travelDirection() &&
                arm.kind==StreetKind::Local,"A perimeter street became part of the motorway");
    }

    // Walk the signed route back from each two-way raceway approach.
    // The two directions of the Beltway have separate exit and entry slips.
    std::array<unsigned,2> fronts{};
    unsigned count=0;
    for (const auto& arm:roads) if (arm.name==parkway) {
        check(arm.northstarDirection==1 && arm.travelDirection()==0 &&
            arm.lanesPerDirection()>=2 && arm.start.x>origin.x+456.f &&
            arm.at(arm.length).x>=origin.x+399.f,"Raceway access left the west frontage");
        if (count<fronts.size()) fronts[count]=arm.junctions[1];
        ++count;
    }
    check(count==2 && fronts[0]!=fronts[1],"Raceway needs two separate west-side junctions");
    for (unsigned end:fronts) {
        std::vector<unsigned> pending{end};
        std::vector<bool> seen(city.junctions().size());
        while (!pending.empty()) {
            const auto node=pending.back();
            pending.pop_back();
            if (seen[node]) continue;
            seen[node]=true;
            for (auto id:city.junctions()[node].streets) {
                const auto& arm=roads[id];
                if (!arm.northstarDirection) continue;
                check(arm.lanesPerDirection()>=2 && !arm.travelDirection() && arm.access==CityStreet::AirportAccess::Public,
                    "Part of the raceway approach blocks return traffic");
                if (arm.junctions[arm.northstarDirection>0?1:0]==node)
                    pending.push_back(arm.junctions[arm.northstarDirection>0?0:1]);
            }
        }
        using namespace route_detail;
        const auto& sections=city.highway().sections();
        const auto& ring=sections.front();
        unsigned movements=0;
        for (const auto& ramp:sections) {
            if (ramp.mainline() || ramp.connector() || ramp.mergeHighway!=0u ||
                !seen[roads[ramp.street].junctions[0]]) continue;
            const auto bit=1u<<((ramp.mergeSide>0.f?2u:0u)+(ramp.entrance?1u:0u));
            check(!(movements&bit) && roads[ramp.street].rampDirection==(ramp.entrance?1:-1),
                "Duplicate or reversed raceway ramp");
            movements|=bit;

            // Both branches share the same gate. Verify the GPS once per
            // slip, with a moving start or finish on the proper carriageway.
            if (end!=fronts.front()) continue;
            const float side=ramp.mergeSide;
            const auto sign=Highway::travelSign(side);
            std::vector<RoadLeg> legs;
            if (ramp.entrance) {
                const auto nextExit=std::ranges::min_element(sections,{},[&](const HighwaySection& r) {
                    if (r.mainline() || r.connector() || r.entrance || r.mergeHighway ||
                        r.mergeSide!=side || r.interchange==ramp.interchange)
                        return std::numeric_limits<float>::max();
                    return ring.station(sign*(r.mergeDistance-ramp.mergeDistance));
                });
                legs=fastestRoute(city,{road,-1},
                    {{nextExit->street,roads[nextExit->street].length*.6f},-1},std::nullopt);
            } else {
                const auto deck=ring.atRouteDistance(ramp.mergeDistance-130.f*sign);
                legs=fastestRoute(city,{},{road,1},HighwayContact{.height=deck.center.y,
                    .distance=deck.distance,.offset=side*Highway::laneCenter(2),.section=0u});
            }
            check(std::ranges::any_of(legs,[&](const RoadLeg& leg) {
                return leg.surface==RouteSurface::Ramp && &sections[leg.section]==&ramp;
            }),"Northstar guidance skips the signed M40 ramp");
        }
        check(movements==15u,"A raceway approach cannot reach both M40 ramp pairs");
    }
}
}
