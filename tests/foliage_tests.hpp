#pragma once

#include "scenery/highway_groves.hpp"
#include "scenery/vegetation_maps.hpp"

namespace relay {

template<class Check>
void verifyFoliage(Check check) {
    for (bool grass:{false,true}) {
        const auto atlas=grass?scenery::meadowAtlas():scenery::canopyAtlas();
        check(atlas.width==atlas.height && atlas.width==(grass?1024:2048) &&
            atlas.rgba.size()==4u*atlas.width*atlas.width,"Plant cutout atlas lost its resolution");
        const int edge=atlas.width/2;
        for (int tile=0;tile<4;++tile) {
            unsigned leaves=0,shadow=0,light=0;
            bool spill=false;
            for (int y=0;y<edge;++y) for (int x=0;x<edge;++x) {
                const auto px=atlas.rgba.data()+4*((y+(tile/2)*edge)*atlas.width+x+(tile%2)*edge);
                if (!px[3]) continue;
                if (std::min({x,y,edge-x-1,edge-y-1})<edge/32) spill=true;
                ++leaves;
                if (px[1]<49) ++shadow;
                if (px[1]>104) ++light;
            }
            const float occupied=float(leaves)/float(edge*edge);
            check(!spill && occupied>(grass?.12f:.26f) && occupied<.71f,
                "Leaf and grass sprays need isolated silhouettes with transparent gaps");
            check(shadow>leaves/30u && light>leaves/50u,"Foliage lost its sun and shade variation");
        }
    }

    const auto& city=cityLayout();
    unsigned sites=0;
    std::optional<V3> first;
    scenery::planVergePatches(city,{},[&](scenery::VergePatch patch){
        const auto p=patch.foot;
        const auto r=patch.radius;
        check(r>=5.f && !city.occupiesService(p,r) && city.sidewalkClearance(p)>r &&
            city.roadClearance(p)>r && city.waterDistance(p.x,p.z)>r,
            "Verge vegetation intrudes on water or an access route");
        if (!first) first=p;
        ++sites;
    });
    check(sites>500 && sites<8500,"Verge planting lost its coverage or exceeded its scene budget");
    if (!first) return;
    scenery::Parcels occupied;
    occupied.insert({*first,{0,0,1},{1,0,0},55.f,70.f});
    scenery::planVergePatches(city,occupied,[&](scenery::VergePatch patch) {
        const auto d=patch.foot-*first;
        check(std::abs(d.x)>27.5f || std::abs(d.z)>35.f,"Verge plants disregard occupied land");
    });
}

} // namespace relay
