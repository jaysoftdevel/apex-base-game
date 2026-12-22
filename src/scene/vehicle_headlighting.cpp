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
    const float power=look.headlight*(1.f-damage.engine*.61f);
    const float candela=11600.f*lighting.beamPower*power;
    const float reach=playerBeamThrow*rf::mix(105.f,156.f,lighting.beamPower);
    const auto road=candela>1.f?lowBeamSupport(wheels):LowBeamSupport{};
    const bool refined=options_.geometry>=3u && options_.localLights>=3u;
    float transmission=0.f;
    float bounceOffset=0.f;
    for (unsigned side=0;side<2u && candela>1.f;++side) {
        const float intact=art.lampOutput(damage,side,true,lod);
        if (intact<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Head,side,lod);
        const auto deformed=art.deformedPoint(damage,lens.position);
        const auto position=rf::transformPoint(pose,deformed);
        const float yaw=(side==0u?-1.f:1.f)*(.009f+.065f*(1.f-intact));
        const auto aim=damagedDirection(art,damage,lens.position,deformed,{yaw,-playerBeamDip-.10f*(1.f-intact),1.f});
        const auto cover=vehicle_material::lampCoverResponse(look.wetness,look.dirt,intact);
        transmission+=.5f*intact*cover.transmission;
        if (refined) bounceOffset+=.5f*intact*cover.transmission*(deformed.x+playerBeamBounceDistance*aim.x);
        auto lamp=gfx::lowBeamLightCandela(position,lowBeamDirection(pose,aim,road),
            candela*intact*cover.transmission,reach,art.headlightTint());
        lamp.shadowId=vehicleLightBase+side;
        lamp.sourceRadiusMetres=lens.radius();
        lamp.sourceSpan=rf::transformVector(pose,lens.span);
        lamp.sourceCrossSpan=rf::transformVector(pose,lens.crossSpan);
        lamp.fogScattering=lighting.beamScattering*(.62f+.48f*cover.surfaceHaze);
        lamp.stableDirectLighting=true;
        renderer_.light(lamp);
    }

    if (options_.localLights>=2u && candela*transmission>800.f) {
        const auto footprint=rf::transformPoint(pose,{bounceOffset/transmission,0.f,playerBeamBounceDistance});
        const float roadHeight=cityCameraSurface(footprint);
        if (std::abs(footprint.y-roadHeight)<1.9f) {
            const float reflected=candela*transmission*.0046f*(1.f-.47f*lighting.rearRoadFilm);
            auto bounce=gfx::spotLightLumens({footprint.x,roadHeight+.14f,footprint.z},{0,1,0},
                reflected,9.5f,.69f,1.42f,{.88f,.76f,.64f,1});
            bounce.sourceRadiusMetres=.80f;
            if (refined) {
                // Approximate one extended patch of reflected flux, anchored
                // to the surviving projectors and aligned to the road grade.
                const V3 up=rf::normalized(rf::mix(V3{0,1,0},road.normal,road.weight));
                const auto across=rf::normalized(rf::cross(up,rf::transformVector(pose,{0,0,1})));
                const auto along=rf::normalized(rf::cross(across,up));
                const float wet=lighting.rearRoadFilm;
                bounce.direction=rf::normalized(up+along*(.12f+.41f*wet));
                bounce.sourceSpan=along*rf::mix(1.05f,2.25f,wet);
                bounce.sourceCrossSpan=across*(.48f+.64f*transmission);
                bounce.sourceRadiusMetres=rf::mix(.68f,.41f,wet);
                // Diffuse bounce should not produce a second visible beam.
                bounce.fogScattering=0.f;
                bounce.contactShadowReach=0.f;
            }
            bounce.stableDirectLighting=true;
            renderer_.light(bounce);
        }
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
    const RearLights rear{&art,&damage,pose,lod,0u,0.f,smooth(.045f,.90f,look.brake),look.headlight,1.f};
    drawRearLightSpill(rear,lighting.rearRoadFilm,1.f,true);
    if (!look.drawInCamera || rear.brake<=.001f) return;
    // A soft depth-tested halo follows each actual optic even without screen bloom.
    // Share intensity over wide lenses rather than adding extra dynamic lights.
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,lod);
        if (output<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,lod);
        const auto normal=rf::normalized(rf::transformVector(pose,lens.normal));
        const auto surface=rf::transformPoint(pose,art.deformedPoint(damage,lens.position));
        const auto sight=eye-surface;
        if (rf::dot(sight,sight)<.04f) continue;
        const float facing=smooth(.08f,.77f,rf::dot(normal,rf::normalized(sight)));
        const float energy=output*rear.brake*facing*look.brakeLampGain;
        if (energy<.004f) continue;
        const bool strip=rf::length(lens.span)>.108f;
        const float size=std::clamp(.142f+1.48f*lens.radius(),.19f,.346f);
        const float alpha=energy*rf::mix(.14f,.22f,lighting.night)*(strip?.51f:1.f);
        const int steps=strip?1:0;
        for (int i=-steps;i<=steps;++i) {
            const auto local=lens.position+lens.span*(.58f*float(i));
            const auto at=rf::transformPoint(pose,art.deformedPoint(damage,local));
            sceneSprites_.push_back({at+normal*.032f,{},{2.85f,.038f,.012f,alpha},
                size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
        }
    }
}

void Scene::drawNpcBeam(const VehicleArt& art,unsigned lod,const Mat4& pose,float distance,float headlight,
                       const Damage& damage,unsigned carIndex) {
    const float left=art.lampOutput(damage,0u,true,lod);
    const float right=art.lampOutput(damage,1u,true,lod);
    const float strength=left+right;
    const float fade=1.f-smooth(trafficHeadlampActivation*.75f,trafficHeadlampActivation,distance);
    const float candela=662.f*strength*headlight*fade*(1.f-damage.engine*.61f);
    if (candela<=1.f) return;

    const auto& leftLamp=art.lamp(VehicleLampKind::Head,0u,lod);
    const auto& rightLamp=art.lamp(VehicleLampKind::Head,1u,lod);
    const auto center=(leftLamp.position*left+rightLamp.position*right)*(1.f/strength);
    const auto position=rf::transformPoint(pose,art.deformedPoint(damage,center));
    // Keep the two visible lenses, with one simplified projector shared by both.
    auto spill=gfx::lowBeamLightCandela(position,lowBeamDirection(pose,{0.f,-.012f,1.f}),candela,
        trafficLowBeamReach,art.headlightTint(),gfx::SpotPattern::TrafficLowBeam);
    spill.shadowId=vehicleLightBase+std::uint64_t(carIndex)*12u;
    spill.sourceRadiusMetres=.12f;
    if (options_.geometry>=3u && options_.localLights>=3u) {
        // Integrate the unresolved pair into one finite-width source.
        // Damage pulls its centre toward the surviving lamp and contracts it.
        const float support=1.f-smooth(24.f,84.f,distance);
        const float paired=2.f*std::min(left,right)/strength;
        const auto span=(rightLamp.position-leftLamp.position)*(.5f*paired*support);
        spill.sourceSpan=rf::transformVector(pose,span);
        spill.fogScattering=.085f*support;
    }
    renderer_.light(spill);
}

void Scene::drawHeadlightOptics(const VehicleArt& art,unsigned lod,const Mat4& pose,const Damage& damage,
                               const ViewBounds& view,float pixelsAtOneMetre,float distance,float power,float night,
                               float reach,bool player) {
    if (power<=.004f || distance<=22.f || distance>=reach) return;
    const auto tint=art.headlightTint();
    const float relative=distance/270.f;
    const float energy=power*rf::mix(player?.19f:.40f,1.f,night)*(1.f-.61f*damage.engine)/(1.f+relative*relative);
    const float glow=energy*smooth(22.f,59.f,distance)*(1.f-smooth(reach*.80f,reach,distance));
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
        const float brightness=glow*intact*facing*upwardGlare*std::max(unresolved,farHandoff);
        if (brightness<=.003f) continue;
        const float separation=std::clamp(radius*.25f,.010f,.029f);
        sceneSprites_.push_back({position+normal*separation,{},
            {tint.r*intensity,tint.g*intensity,tint.b*intensity,brightness},
            size,0.f,0.f,.17f,0.f,gfx::ParticleStyle::Light,{}});
    }
}

} // namespace relay
