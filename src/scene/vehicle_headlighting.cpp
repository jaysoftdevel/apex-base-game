#include "scene.hpp"
#include "draw_helpers.hpp"
#include "vehicle_headlighting.hpp"

namespace relay {

using namespace scene_detail;

namespace {

V3 damagedDirection(const VehicleArt& art,const Damage& damage,V3 point,V3 deformed,V3 aim) {
    if (!damage.scarCount) return aim;
    const V3 tangent=art.deformedPoint(damage,point+aim*.16f)-deformed;
    return rf::dot(tangent,tangent)>.001f?rf::normalized(tangent):aim;
}

V3 lowBeamDirection(const Mat4& pose,V3 aim) {
    const auto forward=rf::normalized(rf::transformVector(pose,aim));
    // Keep the car's pitch on grades, but avoid pointing into the sky when it pitches hard over a bump.
    const auto horizontal=rf::normalized(V3{forward.x,0.f,forward.z});
    if (rf::dot(horizontal,horizontal)<.5f) return {0.f,-.004f,1.f};
    return rf::normalized(horizontal+V3{0.f,std::clamp(forward.y,-.18f,.135f),0.f});
}

} // namespace

void Scene::drawPlayerLights(const VehicleArt& art,unsigned lod,const Mat4& pose,const VehicleLook& look,
                            const CityLighting& lighting) {
    const auto& damage=*look.damage;
    const float power=look.headlight*(1.f-damage.engine*.61f);
    const float candela=rf::mix(6800.f,19200.f,lighting.night)*lighting.beamPower*power;
    const float reach=rf::mix(98.f,156.f,lighting.night);
    for (unsigned side=0;side<2u && candela>1.f;++side) {
        const float intact=art.lampOutput(damage,side,true,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto deformed=art.deformedPoint(damage,lens.position);
        const auto position=rf::transformPoint(pose,deformed);
        const float yaw=(side==0u?-1.f:1.f)*(.012f+.065f*(1.f-intact));
        const auto aim=damagedDirection(art,damage,lens.position,deformed,{yaw,-.0025f-.10f*(1.f-intact),1.f});
        auto lamp=gfx::lowBeamLightCandela(position,lowBeamDirection(pose,aim),candela*intact,reach,art.headlightTint());
        lamp.shadowId=vehicleLightBase+side;
        lamp.sourceRadiusMetres=lens.radius();
        lamp.sourceSpan=rf::transformVector(pose,lens.span);
        lamp.sourceCrossSpan=rf::transformVector(pose,lens.crossSpan);
        lamp.fogScattering=lighting.beamScattering;
        renderer_.light(lamp);
    }

    if (look.reverse) for (unsigned side=0;side<2u;++side) {
        const float intact=art.lampOutput(damage,side,false,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Reverse,side,lod);
        const auto deformed=art.deformedPoint(damage,lens.position);
        const auto position=rf::transformPoint(pose,deformed);
        const auto aim=damagedDirection(art,damage,lens.position,deformed,{side==0u?-.13f:.13f,-.31f,-1.f});
        auto lamp=gfx::spotLightLumens(position,rf::transformVector(pose,aim),130.f*intact,9.f,.30f,.71f,{1.f,.98f,.90f,1.f});
        lamp.shadowId=vehicleLightBase+2u+side;
        lamp.sourceRadiusMetres=lens.radius();
        lamp.contactShadowReach=0.f;
        renderer_.light(lamp);
    }
    const RearLights rear{&art,&damage,pose,lod,0u,0.f,smooth(.045f,.90f,look.brake),look.headlight,1.f};
    drawRearLightSpill(rear,lighting.rearRoadFilm,1.f,true);
}

void Scene::drawNpcBeam(const VehicleArt& art,unsigned lod,const Mat4& pose,float distance,float headlight,
                       const Damage& damage,unsigned carIndex) {
    const float left=art.lampOutput(damage,0u,true,lod);
    const float right=art.lampOutput(damage,1u,true,lod);
    const float strength=left+right;
    const float fade=1.f-smooth(trafficHeadlampActivation*.75f,trafficHeadlampActivation,distance);
    const float candela=1125.f*strength*headlight*fade*(1.f-damage.engine*.61f);
    if (candela<=1.f) return;

    const auto& leftLamp=art.lamp(VehicleLampKind::Head,0u,lod);
    const auto& rightLamp=art.lamp(VehicleLampKind::Head,1u,lod);
    const auto center=(leftLamp.position*left+rightLamp.position*right)*(1.f/strength);
    const auto position=rf::transformPoint(pose,art.deformedPoint(damage,center));
    // Keep the two visible lenses, with one simplified projector shared by both.
    auto spill=gfx::lowBeamLightCandela(position,lowBeamDirection(pose,{0.f,-.0025f,1.f}),candela,
        trafficLowBeamReach,art.headlightTint(),gfx::SpotPattern::TrafficLowBeam);
    spill.shadowId=vehicleLightBase+std::uint64_t(carIndex)*12u;
    spill.sourceRadiusMetres=.12f;
    renderer_.light(spill);
}

void Scene::drawHeadlightOptics(const VehicleArt& art,unsigned lod,const Mat4& pose,const Damage& damage,V3 eye,
                               float distance,float power,float night,float reach,bool player) {
    if (power<=.004f || distance>=reach) return;
    const auto tint=art.headlightTint();
    const float relative=distance/315.f;
    const float energy=power*rf::mix(.25f,1.f,night)*(1.f-.61f*damage.engine)/(1.f+relative*relative);
    const float glow=energy*smooth(11.f,54.f,distance)*(1.f-smooth(reach*.79f,reach,distance));
    const float intensity=player?5.f:2.9f;
    for (unsigned side=0;side<2u;++side) {
        const float intact=art.lampOutput(damage,side,true,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto position=rf::transformPoint(pose,art.deformedPoint(damage,lens.position));
        const auto normal=rf::normalized(rf::transformVector(pose,lens.normal));
        const auto towardEye=rf::normalized(eye-position);
        const float facing=smooth(.19f,.72f,rf::dot(normal,towardEye));
        const float upwardGlare=1.f-.75f*smooth(.018f,.21f,towardEye.y);
        const float brightness=glow*intact*facing*upwardGlare;
        if (brightness<=.003f) continue;
        const float size=rf::mix(.080f,player?.29f:.23f,smooth(32.f,reach,distance));
        lightSprites_.push_back({position+normal*.072f,{},
            {tint.r*intensity,tint.g*intensity,tint.b*intensity,brightness},
            size,0.f,0.f,.17f,0.f,gfx::ParticleStyle::Light,{}});
    }
}

} // namespace relay
