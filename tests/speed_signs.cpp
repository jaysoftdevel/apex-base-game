#include "scenery/speed_signs.hpp"
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
}

int main() try {
    using namespace relay;
    const auto& city=cityLayout();
    std::set<unsigned> limits;
    unsigned urban=0,crossings=0;
    scenery::streetSpeedSigns(city,[&](const CityStreet& road,float along,V3 foot,V3 normal,unsigned kph) {
        const bool forward=rf::dot(road.heading(along,true),normal)<0.f;
        require(!road.travelDirection() || forward==(road.travelDirection()>0),"Wrong-way limit");
        require(!road.rampDirection && !road.tunnel && !road.circleRadius,"Sign in a restricted section");
        const auto lane=road.at(along,road.laneCenter(forward,0));
        require(kph==streetSpeedLimitKph(city,lane) && kph==streetSpeedLimitKph(city,road.at(along)),
            "Speed sign disagrees with posted road rule");
        require(rf::dot(road.lateral(along),foot-road.at(along))*(forward?1.f:-1.f)>road.halfWidth+.82f,
            "Speed sign inside carriageway or on wrong verge");
        require(!city.paving(foot.x,foot.z).driveway,"Speed sign in driveway");
        if (along>35.f && along<road.length-35.f &&
            streetSpeedLimitKph(city,road.at(along+(forward?-10.f:10.f)))!=kph) ++crossings;
        limits.insert(kph);
        ++urban;
        return true;
    });
    require(crossings>0,"No mid-block limit changes");
    for (unsigned limit:{15u,30u,35u,40u,50u,55u,80u,90u})
        require(limits.contains(limit),"Missing street speed zone");

    const auto& highway=city.highway();
    const auto& roads=highway.sections();
    std::vector<std::array<std::vector<float>,2>> posts(roads.size());
    unsigned motorway=0,bores=0;
    scenery::motorwaySpeedSigns(highway,[&](unsigned index,float station,float side,unsigned kph) {
        const auto& road=roads[index];
        require(road.mainline() || (road.regionalLink() && side<0.f),"Wrong motorway carriageway");
        require(kph==motorwaySpeedLimitKph(road),"Wrong host road limit");
        require(!atMotorwayEntry(highway,index,station,side),"Speed sign in a merge opening");
        if (road.stadiumBranch()) require(road.covered(station),"M45 hanging sign outside tunnel");
        else for (float dx:{-4.f,0.f,4.f})
            if (!highway.hasBarrier(index,road.station(station+dx),side)) return false;
        auto& existing=posts[index][side>0.f];
        for (auto s:existing) {
            const float dx=s-station;
            require(std::abs(road.ring()?std::remainder(dx,road.length()):dx)>=190.f,"Duplicate repeater");
        }
        existing.push_back(station);
        ++motorway;
        return true;
    });
    for (unsigned index=0;index<roads.size();++index) {
        const auto& road=roads[index];
        if (road.mainline()) require(!posts[index][0].empty() && !posts[index][1].empty(),
            "Missing speed signs on one carriageway");
        if (road.stadiumBranch() && road.connector()) {
            require(posts[index][0].size()>=2,"Missing M45 entrance or repeater");
            ++bores;
        }
        if (!road.entrance) continue;
        const auto& host=roads[road.mergeHighway];
        require(std::ranges::any_of(posts[road.mergeHighway][road.mergeSide>0.f],[&](float s) {
            float d=(s-road.mergeDistance)*Highway::travelSign(road.mergeSide);
            if (host.ring() && d<0.f) d+=host.length();
            return d>0.f && d<350.f;
        }),"No downstream speed reminder after entry");
    }
    require(bores==2,"Both stadium bores must be signed");
    std::cout<<urban<<" street and "<<motorway<<" motorway speed sign sites checked\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
