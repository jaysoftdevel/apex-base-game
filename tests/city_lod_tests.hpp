#pragma once

#include "scene/city_detail.hpp"
#include "scene/junction_forecast.hpp"
#include <stdexcept>

namespace relay {

inline void testCityLod() {
    using namespace scene_detail;
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    constexpr float base=richBuildingRanges.back();
    constexpr float high=buildingDetailReach(base,94.f);
    static_assert(buildingDetailReach(base,10.f)==base && buildingDetailReach(base,28.f)>base &&
        buildingDetailReach(base,28.f)<high && high*buildingExitScale<cityNearRange);

    // At a crest the first visible upper floors can be below the current
    // frustum. Widen only the preparation bounds, never the draw bounds.
    const auto clip=rf::cameraVisibilityMatrix({0,54,0},{0,0,1},40.f,1.f,.10f,1200.f,1.f);
    const rf::CullingFrustum guard(clip);
    const rf::VisibilityBounds low{{0,6,56},{8,6,5}};
    check(!guard.intersects(low) && guard.intersects(buildingGuardBounds(low,75.f)) &&
        !guard.intersects(buildingGuardBounds({{0,6,-120},{8,6,5}},75.f)),
        "Highway crest must prepare the lower street without sweeping the entire rear hemisphere");

    // Approach, retreat and late upload in the near field must all blend.
    for (float reach:{82.f,164.f,234.f,high}) {
        float previous=0.f;
        for (int k=0;k<=120;++k) {
            const float m=reach*(1.f-.42f*float(k)/120.f);
            const float next=facadeHandoff(previous,m,reach,1.f/60.f,false);
            check(next>=previous && next-previous<.055f,"A wall popped in on approach");
            previous=next;
        }
        check(previous==1.f,"Near wall did not reach full detail");
        for (int k=0;k<=120;++k) {
            const float next=facadeHandoff(previous,reach*(.58f+.48f*float(k)/120.f),reach,1.f/60.f,false);
            check(next<=previous && previous-next<.055f,"A wall popped out on retreat");
            previous=next;
        }
        check(previous==0.f && facadeHandoff(0.f,0.f,reach,.16f,false)<.20f &&
            facadeHandoff(0.f,0.f,reach,0.f,true)==1.f,"Bad skyline endpoint or late upload");
    }

    WorldArt art;
    auto& tile=art.buildingLods.emplace_back();
    tile.halfExtent={75.f,94.f,38.f};
    tile.streamedMeshes={{11u},{23u},{37u}};
    const auto tick=[&](float metres,bool ahead,float turnHold,unsigned missing) {
        const bool wanted=wantsBuildingDetail(tile,metres*metres,high,ahead,turnHold,.1f);
        const bool previous=tile.detailed;
        unsigned requests=0;
        resolveBuildingDetail(tile,wanted,[&](gfx::MeshId mesh) {
            check(tile.detailed==previous && mesh==tile.streamedMeshes[requests++],
                "A partial tile became visible during its mesh requests");
            return mesh.value!=missing;
        });
        check(requests==(wanted?3u:0u),"A missing mesh prevented the other structural requests");
        check(selectedBuildingLayer(&tile,true)!=selectedBuildingLayer(&tile,false),
            "A tile selected both building layers or neither");
        return selectedBuildingLayer(&tile,false);
    };
    check(!tick(high+5.f,true,0.f,0u) && !tick(high-2.f,true,0.f,11u) &&
        tick(high+5.f,true,0.f,0u),"The handoff failed on a partially prepared tower");
    check(tick(high+10.f,false,1.f,0u) && tick(high+10.f,false,0.f,0u) &&
        !tick(high+10.f,true,0.f,23u),"A turn dropped a resident building or eviction lost its fallback");
    check(tick(high-3.f,true,0.f,0u) && !tick(high*buildingExitScale+1.f,false,1.f,0u),
        "Hysteresis leaked beyond the exit distance");
    StaticBatch roof{};
    roof.layer=SceneryLayer::Buildings;
    roof.buildingLod=0u;
    roof.center={70.f,86.f,0.f};
    roof.halfExtent={3.f,2.f,8.f};
    check(distantCityBatch(art,roof),"A far roof inside the raised detail distance was culled by the near mask");
    roof.center={0.f,86.f,0.f};
    check(!distantCityBatch(art,roof),"A nearby roof unnecessarily bypassed broad-phase filtering");

    static_assert(forecastStation(2150.f,0.f)==0.f && forecastStation(2150.f,1.f)==2150.f);
    static_assert(forecastStation(2150.f,1.f/48.f)<18.f);
    JunctionForecast preview;
    // Independent exits must not create an artificial diagonal shortcut.
    preview.exits[0]={{0,0,50},{1,0,0},290.f,120.f};
    preview.exits[1]={{0,0,50},{0,0,1},290.f,120.f};
    preview.count=2;
    const V3 half{7,18,8};
    check(preview.arrival({240,9,40},half)==353.f &&
          preview.arrival({75,9,260},half)==322.f &&
          preview.arrival({145,9,195},half)==JunctionForecast::missed &&
          preview.arrival({-80,9,-45},half)==JunctionForecast::missed,
          "Side-street prediction bridged unrelated exits or missed an edge of a building");

    const auto& layout=cityLayout();
    const auto start=layout.junctions()[foundryWestJunction].position;
    preview.reset(layout,start,{});
    check(preview.count>=2u && preview.current(start) && !preview.current(start+V3{0,7,0}) &&
          !preview.current(start+V3{12,0,0}),"Stationary junction preview failed to track the active street");
    const auto path=std::array{start,start+preview.exits[0].axis*55.f,start+preview.exits[0].axis*110.f};
    preview.reset(layout,start,path);
    check(preview.count && preview.count<=preview.exits.size(),"No exits were forecast while approaching Foundry");
    preview.reset(layout,start+V3{0,12,0},{});
    check(!preview.count,"An elevated route retained the junction beneath it");
}

} // namespace relay
