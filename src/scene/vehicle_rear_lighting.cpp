#include "scene.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"
#include "vehicle_rear_optics.hpp"

namespace relay {

using namespace scene_detail;

namespace {
constexpr Color rearRed{1.f,.042f,.018f,1.f};
}

void Scene::drawRearLensGlow(const RearLights& rear,float gain,float night) {
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const auto& shape=art.brakes(rear.lod);
    // Both circuits share the actual curved lens samples. The centre stop
    // lamp belongs exclusively to the brake circuit.
    const float running=night*rear.running*(rear.index==0u?.32f:.42f);
    const auto draw=[&](const BrakeLens& lens,V3 axis,float output,float base) {
        if (!lens.count || output<=0.f) return;
        const auto normal=rf::normalized(rf::transformVector(rear.pose,axis));
        const auto eye=rear.eye-rf::transformPoint(rear.pose,lens.centre);
        const float facing=smooth(.04f,.66f,rf::dot(normal,rf::normalized(eye)));
        const float energy=gain*(base+rear.brake)*rear.visibility*output*facing;
        if (energy<.002f) return;
        // Weight a continuous strip by covered length. Changing tessellation
        // or detail level must not multiply the energy of the halo.
        for (unsigned j=0;j<lens.count;++j) {
            const auto& section=lens.sections[j];
            const float size=std::clamp(.112f+1.6f*section.thickness,.135f,.285f);
            const float alpha=energy*rf::mix(.42f,.54f,night)*std::min(.45f,lens.pitch/size);
            const auto point=rf::transformPoint(rear.pose,art.deformedPoint(damage,section.point));
            sceneSprites_.push_back({point+normal*.026f,{},{2.54f,.024f,.008f,alpha},
                size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
        }
    };
    float intact=0.f;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        intact+=.5f*output;
        draw(shape.side[side],art.lamp(VehicleLampKind::Tail,side,rear.lod).normal,output,running);
    }
    if (rear.brake>0.f && shape.stop.count && !damage.missing(shape.onBumper?CrashPart::RearBumper:CrashPart::RearDeck))
        draw(shape.stop,{0,0,-1},shape.onBumper?1.f:intact,0.f);
}

void Scene::addNpcRearGlow(const RearLights& rear,const ViewBounds& view,float pixelsAtOneMetre,
                          float night,float fog,float reach) {
    if (rear.distance>=npcRearRange(reach,fog) || (night<=0.f && rear.distance<=24.f)) return;
    const float emission=npcRearIntensity(rear.distance,night,fog,reach,rear.brake)*rear.visibility;
    if (emission<.003f) return;
    const float appearance=smooth(24.f,72.f,rear.distance);
    const float geometryHandoff=smooth(104.f,149.f,rear.distance);
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        if (output<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const auto surface=rf::transformPoint(rear.pose,art.deformedPoint(damage,lens.position));
        const auto normal=rf::normalized(rf::transformVector(rear.pose,lens.normal));
        const auto sightLine=surface-view.origin;
        const float depth=rf::dot(sightLine,view.forward);
        if (depth<=.06f) continue;
        const float facing=smooth(.07f,.64f,rf::dot(normal,rf::normalized(sightLine*-1.f)));
        const float radius=lens.radius();
        const float lensSize=std::clamp(1.70f*std::sqrt(radius*rf::length(lens.span)),.072f,.208f);
        const float metresPerPixel=depth/pixelsAtOneMetre;
        const float unresolved=1.f-smooth(.72f,1.9f,lensSize/metresPerPixel);
        const float handoff=std::max(unresolved,geometryHandoff);
        // Some simplified meshes have locators but no sampled brake strip.
        // Transfer smoothly from the fitted strip to the unresolved core.
        const bool strip=art.brakes(rear.lod).side[side].count!=0u;
        const float support=strip?smooth(24.f,55.f,rear.distance):1.f;
        const float near=night*rear.running*.43f*support;
        const float strength=emission*output*facing*rf::mix(near,1.f,appearance*handoff);
        if (strength<.003f) continue;
        // Hold the red source over roughly one internal pixel when the car mesh
        // is gone. Stay on the lens near the car and retain depth occlusion.
        const float farSize=metresPerPixel*rf::mix(1.10f,1.36f,night);
        const float size=rf::mix(lensSize,std::max(lensSize,farSize),geometryHandoff);
        auto core=colored(rearRed,rf::mix(2.85f,3.54f,night)+1.28f*rear.brake);
        core.a=std::min(strength,1.f);
        sceneSprites_.push_back({surface+normal*.025f,{},core,size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
    }
}

void Scene::drawRearLightSpill(const RearLights& rear,float roadFilm,float capacityFade,bool player) {
    // A damp surface has scattered response. The legible red streak builds
    // as the water film becomes continuous and the brake optic grows brighter.
    const float reflection=roadFilm*(.34f+.66f*roadFilm);
    // A brake lamp also lights the dry aggregate and nearby bodywork. Let
    // roughness determine the highlight width rather than adding a decal.
    const bool refined=options_.geometry>=3u && options_.localLights>=3u;
    const float dry=refined?.126f*(1.f-reflection):0.f;
    const float brakeDry=player && !refined?.088f*(1.f-reflection):dry;
    const float flux=((player?4.1f:3.2f)*rear.running*(dry+reflection)+
        (player?16.8f:10.7f)*rear.brake*(brakeDry+reflection))*rear.visibility*capacityFade;
    if (flux<=0.f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const float detail=player?1.f:1.f-smooth(36.f,129.f,rear.distance);
    // Use the support plane of the rear axle, including banked turns.
    // The chassis plane is the fallback during lost wheel contact.
    V3 ground{},normal{};
    float support=0.f;
    for (unsigned j=2;j<rear.wheels.size();++j) {
        const auto& wheel=rear.wheels[j];
        const float weight=wheel.grounded?wheel.contactBlend*rf::clamp((wheel.normal.y-.55f)/.32f):0.f;
        ground+=wheel.contact*weight;
        normal+=wheel.normal*weight;
        support+=weight;
    }
    if (support>.01f) {
        ground=ground*(1.f/support);
        normal=rf::normalized(normal);
    } else {
        ground=rf::transformPoint(rear.pose,{0,-carSpec(art.model()).ride,0});
        normal=rf::normalized(rf::transformVector(rear.pose,{0,1,0}));
    }
    const bool hybrid=refined && options_.streetReflections==StreetReflections::Hybrid &&
        renderer_.settings().effective.reflections==gfx::Quality::Ultra;
    // Keep the dry component below the denominator's constant term.
    // This preserves increasing output as a road transitions into rain.
    const float coupling=hybrid?.236f/(.36f+.64f*reflection):1.f;
    const Color emission=hybrid?Color{1.f,.018f,.007f,1.f}:rearRed;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        if (output<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const auto& strip=art.brakes(rear.lod).side[side];
        const auto centre=strip.count?strip.centre:lens.position;
        const auto surface=art.deformedPoint(damage,centre);
        const auto position=rf::transformPoint(rear.pose,surface+lens.normal*.012f);
        const auto mirror=rearMirror(position,rear.eye,ground,normal);
        // Keep the optical axis fixed to the housing. A steep downward
        // spotlight and a 7.5 m cutoff used to pin bright circles to the bumper.
        // Leave headroom for the smooth inverse-square range rolloff around
        // the specular point. The shader traces the view ray to the finite
        // emitter per pixel, including across ripples and changes of grade.
        const float range=rf::mix(6.f,std::clamp(2.f+1.85f*mirror.range,8.f,78.f),rf::clamp(3.f*roadFilm));
        auto direction=rf::normalized(V3{lens.normal.x*.23f,-.062f+.12f*lens.normal.y,-1.f});
        if (damage.scarCount) {
            const auto bent=art.deformedPoint(damage,centre+direction*.16f)-surface;
            if (rf::dot(bent,bent)>.001f) direction=rf::normalized(bent);
        }
        auto spill=gfx::spotLightLumens(position,rf::transformVector(rear.pose,direction),flux*output*coupling,
            range,.31f,.98f,emission);
        spill.shadowId=vehicleLightBase+std::uint64_t(rear.index)*12u+4u+side;
        const auto span=[&](V3 v) {
            if (damage.scarCount) v=(art.deformedPoint(damage,centre+v)-art.deformedPoint(damage,centre-v))*.5f;
            return rf::transformVector(rear.pose,v);
        };
        spill.sourceSpan=span(strip.count?strip.span:lens.span);
        spill.sourceCrossSpan=span(strip.count?strip.crossSpan:lens.crossSpan);
        spill.sourceRadiusMetres=std::clamp(.24f*rf::length(spill.sourceCrossSpan),.006f,.018f);
        spill.contactShadowReach=spill.fogScattering=0.f;
        if (refined) {
            // Let water mist scatter a small share of this same red source.
            // Keep the immediate reflection steady under sampled lighting.
            spill.stableDirectLighting=player || (roadFilm>.1f && rear.distance<45.f);
            spill.fogScattering=detail*roadFilm*rf::mix(.13f,.32f,rear.brake);
            spill.contactShadowReach=detail*.38f;
        }
        // The asphalt and objects use their own reflectance. No extra red overlay is painted on the road.
        renderer_.light(spill);
    }
}
}
