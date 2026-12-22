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
    const float summit=city.elevation(southern::summitX,southern::summitZ);
    const float sign=city.elevation(southern::signX,southern::signZ);
    check(summit>500.f && sign>215.f && summit>sign+230.f &&
          sign-city.elevation(southern::signX+14.f,southern::signZ+15.f)>14.f,
          "The Glassport sign must overlook a steep face below the southeast crest");
    for (float back:{0.f,26.f}) {
        const float x=southern::lookoutX-back,z=southern::lookoutZ;
        const V3 eye{x,city.elevation(x,z)+1.70f,z};
        for (float offset:{-65.f,-32.f,0.f,32.f,65.f}) {
            const V3 face{southern::signX+.73f*offset,sign+4.8f,southern::signZ-.68f*offset};
            for (int step=1;step<120;++step) {
                const auto p=rf::mix(eye,face,float(step)/120.f);
                check(city.elevation(p.x,p.z)<p.y,"Terrain obscures the sign from Clover Close");
            }
        }
    }
    for (float into=7.f;into<=18.f;into+=.5f)
        check(city.elevation(southern::lookoutX-into,southern::lookoutZ)<108.28f,
              "The uphill verge blocks the entrance to the overlook");
    const auto uplift=[](float d) { return southern::grade(-d,-d,0.f); };
    check(uplift(4400)-uplift(3800)>1.5f*(uplift(3200)-uplift(2600)),
          "The upper southeast road grades no longer steepen toward the corner");
    float highest=0.f;
    for (float x=-4500.f;x<=4500.f;x+=35.f)
        for (float z=-4500.f;z<=4500.f;z+=35.f)
            highest=std::max(highest,city.elevation(x,z));
    check(highest>500.f && highest<summit+15.f,"The southeast range lost its high point");

    const auto& network=city.highway().sections();
    for (const auto& arm:city.streets()) check(!arm.name.starts_with("M4 Highland Loop"),
        "The former highland orbital is still designated as a motorway");
    for (const auto& [name,point]:std::array<std::pair<std::string_view,V3>,4>{{
            {"M6 Portway",{3000,0,-3240}},{"M4 Highland Pass",{-3550,0,-3120}},{"M5 Northstar",{-1280,0,3100}},
            {"M3 Airport Express",{2170,0,2230}}}}) {
        const auto it=std::ranges::find(network,name,&HighwaySection::name);
        check(it!=network.end() && it->mainline() && !it->ring() && it->length()>3000.f,
              "A regional motorway is missing or closed on itself");
        const auto closest=std::ranges::min_element(it->stations,{},[&](const HighwayStation& s) {
            return rf::flatDistance(s.center,point);
        });
        check(rf::flatDistance(closest->center,point)<160.f,"The branch misses its destination");
        const auto start=it->stations.front().center,finish=it->stations.back().center;
        if (name.starts_with("M4"))
            check(start.z< -2150.f && finish.x< -2300.f && closest->center.y>100.f,
                "The pass must connect the south to the east above the ridge");
        else if (name.starts_with("M6"))
            check(start.x>1700.f && finish.z< -1800.f,"Portway must return from the west to the south");
        else check(start.z>1900.f && (name.starts_with("M3")?finish.x>2100.f:finish.x< -2000.f),
            "An outer motorway returns to the wrong side of town");
        for (const auto& station:it->stations)
            check(!airport::contains(station.center,42.f) && !northstar::reserved(station.center),
                "A regional carriageway enters a reserved venue");
    }
    for (const unsigned id:{37u,38u}) for (const bool entry:{false,true}) {
        check(std::ranges::count_if(city.highway().sections(),[&](const HighwaySection& r){
            return r.interchange==id && r.entrance==entry && !r.connector() && !r.mainline() && r.mergeHighway==0;
        })==1,"Missing an entrance or exit on the city ring");
    }
    check(city.garages().size()==CityLayout::previousGarageCount+4 &&
          city.fuelSites().size()==CityLayout::previousFuelCount+5,"Outer service network incomplete");
    for (auto& site:std::span(city.garages()).subspan(CityLayout::previousGarageCount))
        check(site.kind==Facility::Tuning && !city.insideBeltway(site.stall()),"Expected an outer upgrade garage");
    for (auto& site:std::span(city.fuelSites()).subspan(CityLayout::previousFuelCount))
        check(!city.insideBeltway(site.bay()),"New fuel station is inside the ring");
    for (auto kind:{DestinationKind::Store,DestinationKind::Supermarket})
        check(std::ranges::count_if(city.destinationSites(),[&](const CityDestination& site){
            return site.kind==kind && !city.insideBeltway(site.entrance());
        })==3,"Missing an outer retail site");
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
            check(hit.material.surface==Surface::Asphalt && std::abs(hit.height-origin.y-bankRise(p))<.06f &&
                  rf::dot(hit.normal,bankNormal(p))>.999f,"Northstar asphalt has lost tire contact");
            if (i && r!=Route::Oval) {
                const auto side=rf::normalized(rf::cross(p-samples[i-1],V3{0,1,0}));
                for (float lateral:{-.93f,0.f,.93f}) {
                    const auto q=p+side*(lateral*halfWidth(r));
                    check(std::abs(bankRise(q))<.001f && bankNormal(q).y>.9999f,"Banking extends into a merge");
                }
            }
        }
        if (r==Route::Oval) {
            for (unsigned i:{108u,221u,316u,436u}) {
                const auto dir=rf::normalized(samples[i+1]-samples[i-1]);
                const auto side=rf::cross(dir,V3{0,1,0});
                const auto outside=samples[i]+side*8.f,inside=samples[i]-side*8.f;
                const auto high=city.tirePatch(outside,dir,.34f,.23f);
                const auto low=city.tirePatch(inside,dir,.34f,.23f);
                check(high.height-low.height>3.32f && high.height-low.height<3.48f &&
                      rf::dot(high.normal,side)<-.19f,"Incorrect outer banking or tire normal");
            }
            check(rf::flatDistance(samples.front(),samples.back())<.01f &&
                std::abs(length-(360.f+520.f*rf::pi))<.5f,"The Northstar oval no longer closes");
        } else if (r==Route::Shore) {
            check(edge(samples.front(),Route::East)<-6.95f && edge(samples.back(),Route::East)<-6.95f,
                  "Riverside fork or merge is detached from East Bend");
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

    for (int i=0;i<=80;++i) {
        const auto point=origin+V3{417.f+.25f*i,0,63.95f};
        const auto patch=city.tirePatch(point,{-1,0,0},.34f,.23f);
        check(patch.material.surface==Surface::Asphalt &&
              patch.material.grip>=.99f*surfaceSpec(Surface::Asphalt).grip &&
              std::abs(patch.height-origin.y)<.07f && patch.normal.y>.99f,
              "Visitor parking flares must leave continuous asphalt along the gate road");
    }
    for (float x:{424.f,427.f,430.f}) for (int z=-42;z<=65;++z) {
        const auto point=origin+V3{x,0,float(z)};
        const auto patch=city.tirePatch(point,{0,0,-1},.34f,.23f);
        check(patch.material.surface==Surface::Asphalt && std::abs(patch.height-origin.y)<.075f &&
            patch.normal.y>.99f && city.paving(point.x,point.z).road<0.f,
            "The public visitor aisle has a kerb, missing road mesh or turf across the driveway");
    }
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
    // Keep the new bypass off the venues. Local circulation can remain open.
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
            const auto directSlip=[&](const RoadLeg& leg) {
                return leg.surface==RouteSurface::Ramp && &sections[leg.section]==&ramp;
            };
            // The new M5 has a faster route to the gate on some approaches.
            check(std::ranges::any_of(legs,[&](const RoadLeg& leg) {
                if (directSlip(leg)) return true;
                if (leg.surface!=RouteSurface::Ramp) return false;
                const auto& slip=sections[leg.section];
                return slip.interchange==48u && !slip.connector() && slip.entrance==ramp.entrance;
            }),"Northstar guidance uses neither the M40 nor the M5 raceway approach");
            const auto deck=ring.atRouteDistance(ramp.mergeDistance-130.f*sign);
            const RouteEndpoint foot{{ramp.street,roads[ramp.street].length*.55f},ramp.entrance?1:-1};
            const auto direct=ramp.entrance
                ?fastestRoute(city,foot,{road,1},std::nullopt)
                :fastestRoute(city,{},foot,HighwayContact{.height=deck.center.y,.distance=deck.distance,
                    .offset=side*Highway::laneCenter(2),.section=0u});
            check(std::ranges::any_of(direct,directSlip),"Northstar lost an original direct M40 ramp");
        }
        check(movements==15u,"A raceway approach cannot reach both M40 ramp pairs");
    }
}
}
