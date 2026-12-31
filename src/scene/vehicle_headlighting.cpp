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

} // namespace

void Scene::drawPlayerLights(const VehicleArt& art,unsigned lod,const Mat4& pose,const VehicleLook& look,
                            const CityLighting& lighting,std::span<const Wheel> wheels,V3 eye) {
    const auto& damage=*look.damage;
    const bool authored=art.hasAuthoredLights();
    const RearLights rear{&art,&damage,pose,lod,0u,0.f,smooth(.015f,.86f,look.brake),
        authored?0.f:look.headlight,1.f,eye,wheels};
    // Authored emitters already illuminate the scene. Only add the optical
    // halo of the active brake circuit, leaving the running lights alone.
    if (look.drawInCamera && (rear.brake>0.f || rear.running*lighting.night>0.f))
        drawRearLensGlow(rear,look.brakeLampGain,lighting.night);
    if (authored) return;
    const float power=look.headlight*(1.f-damage.engine*.61f);
    const float candela=11600.f*lighting.beamPower*power;
    const float reach=playerBeamThrow*rf::mix(105.f,156.f,lighting.beamPower);
    const auto road=candela>1.f?lowBeamSupport(wheels):LowBeamSupport{};
    const bool refined=options_.geometry>=3u && options_.localLights>=3u;
    for (unsigned side=0;side<2u && candela>1.f;++side) {
        const float intact=art.lampOutput(damage,side,true,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto deformed=art.deformedPoint(damage,lens.position);
        const float yaw=projectorYaw(lens.position.x,intact);
        const auto aim=damagedDirection(art,damage,lens.position,deformed,{yaw,-playerBeamDip-.10f*(1.f-intact),1.f});
        const auto cover=vehicle_material::lampCoverResponse(look.wetness,look.dirt,intact);
        const auto axis=lowBeamDirection(pose,aim,road);
        // A bank can have many LED cells, but they share one road optic.
        // Keep the entire fitted aperture for highlights on wet surfaces.
        const auto position=rf::transformPoint(pose,deformed+lens.normal*.012f);
        auto lamp=gfx::lowBeamLightCandela(position,axis,
            candela*intact*cover.transmission,reach,art.headlightTint());
        lamp.shadowId=vehicleLightBase+side;
        lamp.sourceSpan=rf::transformVector(pose,lens.span);
        lamp.sourceCrossSpan=rf::transformVector(pose,lens.crossSpan);
        lamp.sourceRadiusMetres=lens.radius();
        lamp.fogScattering=lighting.beamScattering*(.62f+.48f*cover.surfaceHaze);
        lamp.stableDirectLighting=true;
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
        if (refined) {
            lamp.sourceSpan=rf::transformVector(pose,lens.span);
            lamp.sourceCrossSpan=rf::transformVector(pose,lens.crossSpan);
            lamp.stableDirectLighting=true;
        }
        lamp.contactShadowReach=0.f;
        renderer_.light(lamp);
    }
    drawRearLightSpill(rear,lighting.rearRoadFilm,1.f,true);
}

void Scene::drawNpcBeam(const VehicleArt& art,unsigned lod,const Mat4& pose,float distance,float headlight,
                       const Damage& damage,unsigned carIndex) {
    if (art.hasAuthoredLights()) return;
    const float left=art.lampOutput(damage,0u,true,lod);
    const float right=art.lampOutput(damage,1u,true,lod);
    const float strength=left+right;
    const auto budget=trafficLightBudget(runtimeBudget_,options_.geometry);
    const float fade=budget.fade(distance);
    const float candela=662.f*strength*headlight*fade*(1.f-damage.engine*.61f);
    if (candela<=1.f) return;

    // Keep each bank attached to its own lens, even at the last LOD.
    for (unsigned side=0;side<2;++side) {
        const float power=candela*((side?right:left)/strength);
        if (power<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto source=art.deformedPoint(damage,lens.position)+lens.normal*.012f;
        auto spill=gfx::lowBeamLightCandela(rf::transformPoint(pose,source),
            lowBeamDirection(pose,{0.f,-.012f,1.f}),power,
            budget.beamReach,art.headlightTint(),gfx::SpotPattern::TrafficLowBeam);
        spill.shadowId=vehicleLightBase+std::uint64_t(carIndex)*12u+side;
        spill.sourceSpan=rf::transformVector(pose,lens.span);
        spill.sourceCrossSpan=rf::transformVector(pose,lens.crossSpan);
        spill.sourceRadiusMetres=lens.radius();
        if (runtimeBudget_.active()) {
            spill.castShadow=false;
            spill.contactShadowReach=spill.fogScattering=0.f;
        } else if (options_.geometry>=3u && options_.localLights>=3u)
            spill.fogScattering=.085f*(1.f-smooth(24.f,84.f,distance));
        renderer_.light(spill);
    }
}

void Scene::drawHeadlightOptics(const VehicleArt& art,unsigned lod,const Mat4& pose,const Damage& damage,
                               const ViewBounds& view,float pixelsAtOneMetre,float distance,float power,float night,
                               float reach,bool player) {
    if (art.hasAuthoredLights()) return;
    if (power<=.004f || (distance<=22.f && (player || night<=0.f)) || distance>=reach) return;
    const auto tint=art.headlightTint();
    const float relative=distance/270.f;
    const float energy=power*rf::mix(player?.19f:.40f,1.f,night)*(1.f-.61f*damage.engine)/(1.f+relative*relative);
    const float glow=energy*(1.f-smooth(reach*.80f,reach,distance));
    if (glow<=.003f) return;
    const float intensity=player?3.7f:2.08f;
    const float farHandoff=smooth(101.f,145.f,distance);
    const float carPitch=rf::transformVector(pose,{0.f,0.f,1.f}).y;
    for (unsigned side=0;side<2u;++side) {
        const float intact=art.lampOutput(damage,side,true,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto position=rf::transformPoint(pose,art.deformedPoint(damage,lens.position));
        const auto normal=rf::normalized(rf::transformVector(pose,lens.normal));
        const auto toLens=position-view.origin;
        const float depth=rf::dot(toLens,view.forward);
        if (depth<=.06f) continue;
        const auto towardEye=rf::normalized(toLens*-1.f);
        const float facing=smooth(.27f,.80f,rf::dot(normal,towardEye));
        const float aboveAxis=towardEye.y-std::clamp(carPitch,-.09f,.09f);
        const float upwardGlare=1.f-.81f*smooth(.017f,.18f,aboveAxis);
        const float radius=lens.radius();
        const float size=std::clamp(1.48f*std::sqrt(radius*rf::length(lens.span)),.046f,.224f);
        // Feed the integrated emitter sprite when the mesh optic becomes
        // subpixel, and crossfade by distance before the car itself is culled.
        const float unresolved=1.f-smooth(.59f,1.55f,size*.51f*pixelsAtOneMetre/depth);
        // The beam cutoff controls long-range glare, not visibility of the
        // physical projector to a nearby driver sitting above its axis.
        const float proxy=smooth(22.f,59.f,distance)*std::max(unresolved,farHandoff);
        const float lensGlow=player?0.f:.83f*night;
        const float brightness=glow*intact*facing*rf::mix(lensGlow,upwardGlare,proxy);
        if (brightness<=.003f) continue;
        // With the flare only centimetres above the cover a 17 cm soft
        // intersection all but erased the close optic against its own lens.
        const float resolved=player?0.f:night*(1.f-proxy);
        const float separation=std::clamp(radius*.25f,.010f,.029f)+.014f*resolved;
        const float softness=rf::mix(.17f,.032f,resolved);
        const auto& profile=art.brakes(lod).front[side];
        // A single glow per lamp replaces individual contour sprites. The
        // actual lit mesh and its normal long-range handoff stay visible.
        const float contour=profile.count && (player || !runtimeBudget_.active())?
            resolved*(1.f-smooth(27.f,56.f,distance)):0.f;
        if (contour>0.f) {
            for (unsigned i=0;i<profile.count;++i) {
                const auto& section=profile.sections[i];
                const auto p=rf::transformPoint(pose,art.deformedPoint(damage,section.point));
                const float diameter=std::clamp(.05f+1.4f*section.thickness,.075f,.18f);
                const float alpha=brightness*contour*std::min(.55f,profile.pitch/diameter);
                sceneSprites_.push_back({p+normal*separation,{},
                    {tint.r*intensity,tint.g*intensity,tint.b*intensity,alpha},
                    diameter,0.f,0.f,softness,0.f,gfx::ParticleStyle::Light,{}});
            }
        }
        if (contour<1.f) sceneSprites_.push_back({position+normal*separation,{},
            {tint.r*intensity,tint.g*intensity,tint.b*intensity,brightness*(1.f-contour)},
            size*(1.f+.26f*resolved),0.f,0.f,softness,0.f,gfx::ParticleStyle::Light,{}});
    }
}

} // namespace relay
