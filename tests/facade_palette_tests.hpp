#pragma once

#include "scenery/building_design.hpp"
#include "scenery/materials.hpp"
#include "scene/city_detail.hpp"
#include "scene/window_light.hpp"

#include <array>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>

namespace relay::test {

inline void facadePalette() {
    using namespace scenery;
    using namespace scene_detail;
    constexpr auto count=facadeMaterials.front().size()*facadeMaterials.size();
    static_assert(count*2u==240u);
    static_assert(facadeResidentEdge(64,18,0)==256 && facadeResidentEdge(64,8,0)==128 &&
        facadeResidentEdge(64,8,3)==128 && facadeResidentEdge(64,8,1)==64 &&
        facadeResidentEdge(64,0,0)==64);
    static_assert(facadeLightLevel(1024,18,256)==2 && facadeLightLevel(1024,18,1024)==1 &&
        facadeLightLevel(768,8,512)==2 && facadeLightLevel(768,8,2048)==0);
    {
        std::array<unsigned char,12> night{0,0,0,255,140,110,60,243,0,0,0,255};
        constexpr std::array<unsigned char,12> tint{255,255,255,255,170,170,170,255,0,0,0,255};
        bakeFacadeBounce(night,tint);
        if (night!=std::array<unsigned char,12>{5,6,8,255,140,110,60,243,0,0,0,255})
            throw std::runtime_error("Facade bounce must follow cladding without altering lit windows or alpha");
        gfx::Material wall;
        wall.albedoTexture={1};
        wall.normalTexture={2};
        wall.ormTexture={3};
        wall.emissive={2.f,2.f,2.f,1.f};
        for (unsigned id=0;id<4;++id) {
            auto broken=wall;
            broken.emissiveTexture={id};
            resolveWindowLight(broken,1.f,1.f,true);
            if (broken.emissiveTexture.value || broken.filterDistantEmission ||
                broken.emissive.r || broken.emissive.g || broken.emissive.b || broken.albedoTexture.value!=1)
                throw std::runtime_error("A missing or aliased window mask lit a whole facade");
        }
        auto valid=wall;
        valid.emissiveTexture={4};
        resolveWindowLight(valid,1.f,.5f,true);
        if (valid.emissiveTexture.value!=4 || valid.emissive.r!=1.f || !valid.filterDistantEmission)
            throw std::runtime_error("Valid facade lighting did not survive the mask check");
        gfx::Material lamp;
        lamp.emissive={1.f,.5f,.2f,1.f};
        resolveWindowLight(lamp,1.f,1.f);
        if (lamp.emissive.r!=1.f) throw std::runtime_error("An untextured individual window went dark");
    }
    std::set<std::string_view> names;
    for (const auto& group:facadeMaterials) for (const auto& atlas:group) {
        if (!names.emplace(atlas.texture).second || !windowLightFinish(atlas.finish,false) ||
            (quayFacade(atlas.finish) && (facadeRows(atlas.finish)!=8 || facadeColumns(atlas.finish)!=8)))
            throw std::runtime_error("Invalid or repeated facade map or pane layout");
    }
    std::array<bool,Count> selected{};
    for (const auto family:{FacadeFamily::Glass,FacadeFamily::Concrete,FacadeFamily::Historic,
            FacadeFamily::Residential,FacadeFamily::Industrial,FacadeFamily::Modern}) {
        for (unsigned id=1;id<=4096u;++id) {
            BuildingDesign design{};
            design.family=family;
            design.kind=family==FacadeFamily::Historic?BuildingKind::Rowhouse:
                family==FacadeFamily::Residential?BuildingKind::House:
                family==FacadeFamily::Industrial?BuildingKind::Workshop:BuildingKind::Apartments;
            design.facadeOrdinal=id;
            const auto one=buildingFacadeAppearance(design,19u);
            const auto two=buildingFacadeAppearance(design,793u);
            if (one.atlas!=two.atlas || one.seed!=two.seed || one.cladding!=two.cladding ||
                (family==FacadeFamily::Glass && !glazedFacade(one.atlas)) ||
                (one.atlas==FacadeBrickArch && family!=FacadeFamily::Historic))
                throw std::runtime_error("Parcel identity changed between building layers");
            selected.at(one.atlas)=true;
        }
    }
    for (const auto& group:facadeMaterials) for (const auto& atlas:group)
        if (!selected[atlas.finish] || !selected[secondFacades[atlas.finish]])
            throw std::runtime_error("A facade palette entry cannot be assigned");
    for (const auto original:facadeSources) {
        const auto second=secondFacades[original];
        if (!windowLightFinish(second,false) || facadeRows(original)!=facadeRows(second) ||
            facadeColumns(original)!=facadeColumns(second) || glazedFacade(original)!=glazedFacade(second) ||
            districtProfile(original)!=districtProfile(second))
            throw std::runtime_error("A window variant lost its physical grid or glazing");
    }

    static_assert(skylineTextureEdge(1480.f,2048,1.f,true)==128 &&
        skylineTextureEdge(650.f,2048,1.f,true)==256 && skylineTextureEdge(470.f,2048,1.f,true)==512 &&
        skylineTextureEdge(490.f,128,1.f,true)==128);
    static_assert(interiorTextureEdge(170.f,512,1.f)==64 && interiorTextureEdge(120.f,512,1.f)==128 &&
        interiorTextureEdge(75.f,512,1.f)==256 &&
        interiorTextureEdge(28.f,512,1.f)==256 && interiorTextureEdge(10.f,64,1.f)==64);
    const std::array straight{ForecastSegment{{0,0,0},{0,0,1},0.f,660.f}};
    const rf::VisibilityBounds side{{364,15,62},{20,15,11}};
    const auto target=[&](float arrival) {
        const float d=approachTextureDistance(straight,side,366.f,450.f,12.f,arrival,1.f);
        return buildingTextureEdge(d,4096,1.f);
    };
    if (target(std::numeric_limits<float>::max())!=256 || target(482.f)!=512 ||
        textureScanChange(false,{0,0,100},.94f)!=ScanChange::Continue ||
        textureScanChange(false,{0,0,3},-.9f)!=ScanChange::Reorient ||
        textureScanChange(false,{0,0,560},1.f)!=ScanChange::Restart ||
        textureScanChange(true,{0,0,0},1.f)!=ScanChange::Restart)
        throw std::runtime_error("Building forecast lost a side street or restarted on a moving camera");
}

} // namespace relay::test
