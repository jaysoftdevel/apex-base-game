#pragma once

#include "scene/vehicle_contacts.hpp"
#include "vehicle_materials.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace relay {

template<class Check>
void verifyVehicleShadowContacts(Check check) {
    const float dry=scene_detail::underbodyOcclusion(true,true,0.f,0.f);
    const float wet=scene_detail::underbodyOcclusion(true,true,0.f,1.f);
    check(dry>0.f && dry<scene_detail::underbodyOcclusion(false,true,0.f,0.f) &&
          wet>.90f && wet<=1.f && wet>=scene_detail::underbodyOcclusion(true,true,1.f,.7f),
          "Ambient and wet-road occlusion were not separated");
    gfx::Draw ordinary;
    ordinary.material.alphaMode=gfx::AlphaMode::Blend;
    check(ordinary.fragmentMode()==unsigned(gfx::AlphaMode::Blend),"Ordinary transparency became a contact");
    ordinary.contactOcclusion=true;
    ordinary.material.alphaMode=gfx::AlphaMode::Opaque;
    check(ordinary.fragmentMode()==unsigned(gfx::AlphaMode::Opaque),"Contact mode leaked into the opaque pipeline");
    for (const auto& finish:paintFinishes) {
        gfx::Material dryPaint,wetPaint,dirtyPaint;
        vehicle_material::paint(dryPaint,finish.color,finish.optics,0.f,0.f);
        vehicle_material::paint(wetPaint,finish.color,finish.optics,1.f,0.f);
        vehicle_material::paint(dirtyPaint,finish.color,finish.optics,1.f,1.f);
        check(wetPaint.clearcoatRoughness<dryPaint.clearcoatRoughness &&
              wetPaint.clearcoatRoughness>=.105f && wetPaint.clearcoatRoughness<dirtyPaint.clearcoatRoughness &&
              wetPaint.roughness>=dryPaint.roughness && dirtyPaint.clearcoat<wetPaint.clearcoat,
              "Wet lacquer lost its filtered top highlight or dirt response");
        auto gloss=wetPaint,filmed=dirtyPaint;
        vehicle_material::npcLacquer(gloss);
        vehicle_material::npcLacquer(filmed);
        check(gloss.albedo.r==wetPaint.albedo.r && gloss.wetness==wetPaint.wetness &&
              gloss.clearcoat>=wetPaint.clearcoat && gloss.clearcoat<=1.f &&
              gloss.indirectSpecular>=wetPaint.indirectSpecular && gloss.indirectSpecular<=1.f &&
              gloss.clearcoatRoughness<wetPaint.clearcoatRoughness && gloss.roughness<=wetPaint.roughness &&
              filmed.clearcoat<gloss.clearcoat && filmed.roughness>gloss.roughness,
              "NPC lacquer lost the paint finish or weather response");
    }
    {
        using vehicle_material::OpticalSurface;
        gfx::Material pane;
        pane.albedo={.68f,.75f,.8f,.15f};
        pane.roughness=.12f;
        pane.glassReflectance=.046f;
        pane.alphaMode=gfx::AlphaMode::Blend;
        auto front=pane,side=pane,rear=pane,roof=pane,cover=pane;
        vehicle_material::npcGlass(front,OpticalSurface::Windshield,false);
        vehicle_material::npcGlass(side,OpticalSurface::SideGlass,false);
        vehicle_material::npcGlass(rear,OpticalSurface::SideGlass,true);
        vehicle_material::npcGlass(roof,OpticalSurface::RoofGlass,false);
        vehicle_material::npcGlass(cover,OpticalSurface::TailCover,false);
        check(front.albedo.a>pane.albedo.a && side.albedo.a>front.albedo.a &&
              rear.albedo.a>side.albedo.a && roof.albedo.a<1.f &&
              side.glassReflectance>front.glassReflectance && front.glassReflectance>pane.glassReflectance &&
              side.roughness<pane.roughness && side.alphaMode==gfx::AlphaMode::Blend &&
              cover.albedo.a==pane.albedo.a && cover.glassReflectance==pane.glassReflectance,
              "NPC privacy film must keep the windshield clearer and leave lamp covers alone");
    }
    for (const auto model:{CarClass::SolsticeR,CarClass::GritlinePickup}) {
        const auto& car=carSpec(model);
        const auto pose=rf::compose({0.f,car.ride,0.f});
        std::array<Wheel,4> wheels{};
        for (unsigned i=0;i<4u;++i) {
            auto& wheel=wheels[i];
            wheel.grounded=true;
            wheel.contactBlend=1.f;
            wheel.contact=car.wheelMount(i);
            wheel.contact.y=0.f;
            wheel.springLength=car.ride+wheelMountHeight-car.radius(i<2);
            wheel.deflection=.013f;
        }
        Damage damage{};
        std::array<bool,5> emitted{};
        float halfLength=0.f;
        const auto draw=[&](float floorFallback,float tread=1.f) {
            emitted.fill(false);
            scene_detail::vehicleContacts(car,pose,wheels,damage,{},100u,1.f,floorFallback,[&](const gfx::Draw& d) {
                const auto spot=unsigned(d.objectId-100u);
                check(spot<5u && !emitted[spot],"Vehicle contact submitted more than once");
                emitted.at(spot)=true;
                check(!d.material.castShadow && !d.material.receiveShadow && !d.material.castLocalShadow &&
                      !d.captureInReflections && !d.captureInProbes,
                      "Ambient fallback was lit, reflected or added to the shadow map");
                const auto& m=d.modelMatrix.value();
                const float lift=m.m[13]-(spot<4u?wheels[spot].contact.y:0.f);
                check(d.fragmentMode()==4u && d.material.alphaMode==gfx::AlphaMode::Blend &&
                      d.material.albedo.a>0.f && d.material.albedo.a<=1.f &&
                      lift>.044f && lift<.053f,
                      "Road paint occluded a contact or its unlit path was lost");
                const float hw=rf::length(rf::transformVector(m,{1,0,0}));
                const float hl=rf::length(rf::transformVector(m,{0,0,1}));
                if (spot==4u) {
                    check(hw<=car.width*.501f && hl<=car.length*.501f,
                          "Fallback floor darkened the road beyond the chassis");
                } else {
                    check(hw<=car.tread(spot<2)*.5f+.023f && hl<car.radius(spot<2),
                          "Contact patch is wider or longer than the tyre");
                    if (!spot) halfLength=hl;
                }
            },tread);
            return std::count(emitted.begin(),emitted.end(),true);
        };
        check(draw(0.f)==4 && !emitted[4],"Sun shadow received an extra chassis silhouette");
        const auto lightlyLoaded=halfLength;
        wheels[0].deflection=.028f;
        check(draw(1.f)==5 && halfLength>lightlyLoaded,"Ground contact ignored tyre compression");
        check(draw(wet,0.f)==1 && emitted[4],"Distant individual tread patches escaped the cutoff");
        wheels[0].contact.y=.13f;
        check(draw(wet)==4 && !emitted[4],"Chassis occlusion crossed a raised kerb");
        wheels[0].contact.y=0.f;
        damage.detached=crashPart(CrashPart::LeftFrontWheel);
        check(draw(0.f)==3 && !emitted[0],"Detached wheel still shaded the road");
        for (auto& wheel:wheels) wheel.grounded=false;
        check(draw(1.f)==0,"Airborne vehicle retained its contact shadow");
    }
}

}
