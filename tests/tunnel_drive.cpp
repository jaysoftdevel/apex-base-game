#include "city/tunnels.hpp"
#include "road_rules.hpp"
#include "vehicle.hpp"
#include "vehicle_audio.hpp"
#include <jsd/filesystem.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
}

int main(int argc,char** argv) try {
    using namespace relay;
    const auto& city=cityLayout();
    unsigned junctions=0;
    for (const auto& node:city.junctions()) {
        if (node.streets.size()<3u || node.motorwayFork || node.islandRadius) continue;
        unsigned best=0;
        for (auto id:node.streets) best=std::max(best,streetApproachPriority(city.streets()[id]));
        for (auto id:node.streets) {
            const auto& s=city.streets()[id];
            if (s.travelDirection() || streetApproachPriority(s)>=best) continue;
            const auto& marks=approachMarkings(city,id,&city.junctions()[s.junctions[0]]==&node);
            if (marks.signalled) continue;
            require(marks.giveWay,"Uncontrolled side road needs a yield marking");
            ++junctions;
        }
    }
    require(junctions>0,"No side roads checked");
    for (const auto& plan:tunnels::routes) {
        const auto& s=city.streetBetween(plan.from,plan.to);
        require(s.tunnel && &tunnels::plan(s)==&plan && !s.travelDirection(),"Missing two-way tunnel");
        require(s.length>plan.portal*2.f+100.f,"Insufficient covered run");
        for (const float side:{-3.f,0.f,3.f}) {
            float last=0;
            for (float t=0;t<s.length;t+=1.f) {
                auto p=s.at(t,side);
                p.y=city.elevation(p.x,p.z);
                require(std::isfinite(p.y) && (!t || std::abs(last-p.y)<.14f),"Excessive tunnel grade");
                last=p.y;
                if (std::min(t,s.length-t)>plan.portal+12.f) {
                    const float clearance=(s.tunnel==1?tunnels::stadiumDeck-p.y:plan.cut)-tunnels::slab-.34f;
                    require(clearance>5.f,"Insufficient lamp clearance");
                    require(tunnels::enclosure(city,p+V3{0,2,0})>.99f,"Acoustic hole inside tunnel");
                    require(tunnels::enclosure(city,p+V3{0,10,0})==0.f,"Enclosure leaked onto roof");
                }
            }
        }
        require(tunnels::enclosure(city,s.start)==0.f,"Tunnel reflections at open junction");
    }
    if (argc!=2) throw std::invalid_argument("Provide engine bank directory");
    const auto folder=jsd::utf8_path(argv[1]);
    for (const char* name:{"relay-i4","relay-i6","relay-v8","relay-v10"}) {
        const auto profile=loadEngineAudioProfile(folder/name);
        require(profile.layers.size()==8 && !profile.lift.pcm.samples.empty(),"Incomplete sample bank");
        for (const auto& layer:profile.layers)
            require(layer.rms>.01f && layer.rms<.50f,"Invalid engine level");
    }
    for (unsigned i=0;i<carModelCount;++i) {
        const auto model=CarClass(i);
        if (!playableCar(model) && !installedTraffic(model)) continue;
        const auto family=engineCalibration(model);
        require(unsigned(family)<carCount && factoryCarIndex(family)<factoryCarCount,"Invalid audio profile");
        if (playableCar(model))
            require(carSpec(family).cylinders==carSpec(model).cylinders,"Mismatched powertrain");
    }
    std::cout<<junctions<<" yield approaches, four tunnels and four sound banks verified\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
