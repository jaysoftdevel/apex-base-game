#include "app/drive_route.hpp"
#include "hud/minimap_location.hpp"
#include "scene/vehicle_rear_optics.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
}

int main() try {
    using namespace relay;
    using namespace scene_detail;
    const auto closeHalo=npcTurnHalo(.055f,1.f,6.f,1.f);
    require(closeHalo.alpha>.99f && closeHalo.core>.07f && closeHalo.spread>2.f*closeHalo.core,
            "Close indicator needs a distinct core and soft halo");
    require(npcTurnHalo(.055f,-1.f,6.f,1.f).alpha==0.f &&
            npcTurnHalo(.055f,1.f,6.f,0.f).alpha==0.f,
            "Back-facing or broken lamp produced a halo");
    const auto distantHalo=npcTurnHalo(.055f,1.f,96.f,.8f);
    require(distantHalo.alpha>0.f && distantHalo.alpha<.8f && npcTurnHalo(.055f,1.f,108.f,1.f).alpha==0.f,
            "Turn halo did not fade out");

    const auto& city=cityLayout();
    using Route=app::drive::Itinerary;
    const Route route(OpenWorld{});
    const auto entrance=route.stops[Route::TunnelEntry].motorway;
    require(entrance.has_value(),"Missing motorway tunnel");
    const auto& section=city.highway().sections()[entrance->section];
    hud_detail::MinimapLocation label;
    const auto read=[&](const app::drive::Pose& f) {
        return label.update(city,f.position+V3{0,.53f,0},f.heading,true,"Track");
    };
    std::string_view previous;
    unsigned changes=0,covered=0;
    float start=0.f;
    for (const auto& frame:route.frames) {
        const auto place=read(frame);
        require(!place.road.empty() && !place.district.empty(),"Blank map label");
        if (place.road!=previous) {
            require(!changes || frame.metres-start>=10.f,"Brief intersecting street name");
            start=frame.metres;
            previous=place.road;
            ++changes;
        }
        if (frame.metres>route.ends[Route::TunnelEntry]+25.f &&
            frame.metres<route.ends[Route::TunnelExit]-25.f) {
            require(place.road==section.name,"A surface street overrode the tunnel label");
            ++covered;
        }
    }
    require(changes>=10 && covered>100,"Did not replay enough road and tunnel transitions");
    const auto& origin=route.frames.front();
    const auto reset=read(origin);
    const auto fresh=hud_detail::MinimapLocation{}.update(city,origin.position+V3{0,.53f,0},origin.heading,true,"Track");
    require(reset.road==fresh.road && reset.district==fresh.district,
            "A benchmark seek kept the previous location");
    for (int i=0;i<60;++i) {
        const auto still=label.update(city,origin.position+V3{.07f*float(i%2),.53f,0},
                                      i%2?origin.heading:origin.heading*-1.f,true,"Track");
        require(still.road==reset.road && still.district==reset.district,"Label changed while stopped");
    }
    require(label.update(city,origin.position,origin.heading,false,"Track").road=="Track",
            "Race retained an open-world road name");
    std::cout<<changes<<" street labels and "<<covered<<" underground positions checked\n";
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
