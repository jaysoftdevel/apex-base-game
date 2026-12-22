#pragma once

#include "city/port.hpp"
#include "scenery/building_design.hpp"
#include "scenery/regional_materials.hpp"
#include "scenery/stream_plan.hpp"

#include <stdexcept>

namespace relay {

inline void testHarborSurfaces(const CityLayout& city) {
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    const auto wheel=[&](float x,float z) {
        return city.tirePatch({x,0,z},{0,0,1},.33f,.25f).material;
    };
    const auto hard=[&](float x,float z) {
        const auto m=wheel(x,z);
        const auto& spec=surfaceSpec(Surface::Concrete);
        check(m.surface==Surface::Concrete && std::abs(m.grip-spec.grip)<.001f &&
              std::abs(m.rolling-spec.rolling)<.001f && m.loose<.001f && m.compaction>.999f,
              "Dock pavers lost their solid concrete tire contact");
    };
    // Sweep both piers, the loading yards and southern quay, away from public
    // carriageways. Include points in several different streaming cells.
    unsigned tested=0;
    for (auto yard:port::yards)
        for (float x=yard.x0+4.f;x<yard.x1;x+=28.f) for (float z=yard.z0+3.f;z<yard.z1;z+=21.f) {
            if (!port::paved(x,z) || city.waterDistance(x,z)<2.f ||
                city.sidewalkClearance({x,0,z})<2.f || city.occupiesService({x,0,z},2.f)) continue;
            const auto body=city.ground(x,z,false).material;
            check(body.surface==Surface::Concrete,"Off-road harbor paving classified as turf");
            hard(x,z);
            ++tested;
        }
    check(tested>420u,"Harbor paving samples are missing");
    for (auto g:port::gardens) {
        hard(g.x+11.f,g.z);
        for (float side:{-1.f,1.f}) for (float row:{-1.f,1.f}) {
            const auto m=wheel(g.x+side*12.f,g.z+row*8.f);
            check(m.surface==Surface::Grass && m.grip<surfaceSpec(Surface::Concrete).grip,
                  "A park lawn inherited quay friction");
        }
    }
    for (float axis:{-3245.f,-3595.f}) {
        hard(4100.f,axis);
        for (float side:{-20.f,20.f})
            check(wheel(4100.f,axis+side).surface==Surface::Asphalt,"The industrial apron overrode pier streets");
    }
    check(city.waterAt(4050,-3420) && !port::paved(3119,-3860),"Quay limits no longer match the coast");
}

inline void testRegionalMaterials() {
    using namespace scenery;
    static_assert(quarterFinish(quarterAt({0,0,800}))==NorthEnamel);
    static_assert(quarterFinish(quarterAt({-800,0,0}))==EastBasalt);
    static_assert(quarterFinish(quarterAt({0,0,-800}))==SouthClay);
    static_assert(quarterFinish(quarterAt({800,0,0}))==WestAlloy);
    for (auto finish:{NorthEnamel,EastBasalt,SouthClay,WestAlloy,DockPavers,HullPlate,FreightRibs}) {
        float lo=1.f,hi=0.f;
        for (unsigned j=0;j<179;++j) {
            const auto s=regionalTexel(finish,float(j)/179.f,float(j*13u%179u)/179.f,j);
            const auto unit=[](float v){return v>=0.f && v<=1.f;};
            if (!(unit(s.roughness) && unit(s.metalness) && unit(s.occlusion) &&
                  unit(s.waterRetention) && std::isfinite(s.height) && std::isfinite(rf::length(s.color))))
                throw std::runtime_error("Regional shader emitted invalid surface channels");
            lo=std::min(lo,s.height);
            hi=std::max(hi,s.height);
        }
        if (hi-lo<.005f) throw std::runtime_error("Missing surface relief");
    }
}

inline void testStreamPlan() {
    using namespace scenery;
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    CityVisuals city;
    auto& cells=city.cells;
    const auto add=[&](V3 p){ city.add(p,[]{}); };
    const auto at=[&](V3 p){ return cells.find(CityVisuals::cellAt(p)); };
    StreamPlan plan;
    constexpr V3 eye{10,0,10},bend{10,0,452},far{2060,0,452},side{296,0,17},other{-270,0,0};
    constexpr std::array path{eye,bend,far};
    constexpr std::array exits{scene_detail::StreamBranch{eye,{1,0,0},325,88}};
    add(side); add(other); add(bend); add(far);
    city.addTerrain(bend,[]{ return TerrainTile{}; });
    city.addTerrain(bend,[]{ return TerrainTile{}; });
    const auto local=[&]{return plan.refresh(cells,eye,path,exits,68,nullptr,.015f);};
    check(local() && plan.nextGeometry(cells)==at(bend) && plan.nextTerrain(cells)==at(bend),
          "Route bend did not preload terrain and geometry together");
    at(bend)->second.terrain.pop_front();
    check(!local() && plan.nextTerrain(cells)==at(bend),"Repeated work or skipped terrain at the same location");
    cells.erase(at(bend));
    check(plan.nextGeometry(cells)==at(side) && plan.nextTerrain(cells)==cells.end(),
          "Legal side street skipped or erased cell retained");
    cells.erase(at(side));
    cells.erase(at(other));
    check(plan.nextGeometry(cells)==at(far),"Distant end of a bend did not preload beyond the local radius");
    add({-3800,0,-2460});
    check(plan.refresh(cells,{-3800,0,-2460},{},{},0,nullptr,.01f) &&
          plan.nextGeometry(cells)==at({-3800,0,-2460}),"Fast travel retained previous district priority");
    cells.clear();
    for (int i=0;i<36;++i) add({float(i%6)*110.f,0,float(i/6)*110.f});
    plan.invalidate();
    for (int n=0;n<40 && !cells.empty();++n) {
        local();
        auto i=plan.nextGeometry(cells);
        if (i!=cells.end()) cells.erase(i);
    }
    check(cells.empty(),"A filled read-ahead queue starved remaining cells");
}

} // namespace relay
