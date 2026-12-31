#include "scene.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"
#include "vehicle_rear_optics.hpp"
#include <frontier/punctual.hpp>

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
    const bool player=rear.index==0u;
    const auto halo=rearHalo(rear.brake,player);
    const float running=night*rear.running*(player?.32f:.42f);
    const auto draw=[&](const BrakeLens& lens,V3 axis,float output,float base,unsigned bank) {
        if (!lens.count || output<=0.f) return;
        auto color=art.hasAuthoredLights()?colored(shape.brakeTint[bank],2.54f):Color{2.54f,.024f,.008f,1.f};
        if (std::max({color.r,color.g,color.b})<=0.f) return;
        const auto normal=rf::normalized(rf::transformVector(rear.pose,axis));
        const auto eye=rear.eye-rf::transformPoint(rear.pose,lens.centre);
        const float facing=smooth(.04f,.66f,rf::dot(normal,rf::normalized(eye)));
        const float energy=gain*(base+halo.brake*brakeGlowGain)*rear.visibility*output*facing;
        if (energy<.002f) return;
        // Weight a continuous strip by covered length. Changing tessellation
        // or detail level must not multiply the energy of the halo.
        for (unsigned j=0;j<lens.count;++j) {
            const auto& section=lens.sections[j];
            const float size=halo.radius(section.thickness);
            color.a=energy*rf::mix(.42f,.54f,night)*std::min(.45f,lens.pitch/size);
            const auto point=rf::transformPoint(rear.pose,art.deformedPoint(damage,section.point));
            sceneSprites_.push_back({point+normal*.026f,{},color,
                size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
        }
    };
    float intact=0.f;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        intact+=.5f*output;
        draw(shape.side[side],art.lamp(VehicleLampKind::Tail,side,rear.lod).normal,output,running,side);
    }
    if (rear.brake>0.f && shape.stop.count && !damage.missing(shape.onBumper?CrashPart::RearBumper:CrashPart::RearDeck))
        draw(shape.stop,{0,0,-1},shape.onBumper?1.f:intact,0.f,2u);
}

void Scene::addNpcRearGlow(const RearLights& rear,const ViewBounds& view,float pixelsAtOneMetre,
                          float night,float fog,float reach) {
    const float emission=npcRearIntensity(rear.distance,night,fog,reach,rear.brake)*rear.visibility;
    if (emission<=0.f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const bool authored=art.hasAuthoredLights();
    const float appearance=smooth(25.f,62.f,rear.distance);
    if (appearance<=0.f) return; // Resolved lamps use their emissive triangles.
    const float geometryHandoff=smooth(92.f,137.f,rear.distance);
    const auto draw=[&](V3 local,V3 axis,float lensSize,Color color,float output) {
        if (output<=0.f) return;
        const auto surface=rf::transformPoint(rear.pose,art.deformedPoint(damage,local));
        const auto normal=rf::normalized(rf::transformVector(rear.pose,axis));
        const auto sightLine=surface-view.origin;
        const float depth=rf::dot(sightLine,view.forward);
        if (depth<=.06f) return;
        const float facing=smooth(.07f,.64f,rf::dot(normal,rf::normalized(sightLine*-1.f)));
        const float metresPerPixel=depth/pixelsAtOneMetre;
        const float unresolved=1.f-smooth(.72f,1.9f,lensSize/metresPerPixel);
        const float handoff=appearance*std::max(unresolved,geometryHandoff);
        const float strength=emission*output*facing*handoff;
        if (strength<=0.f) return;
        // Hold one internal pixel after the mesh retires. Preserve the same
        // distance fade as the physical lights, including the last few metres.
        const float farSize=metresPerPixel*rf::mix(1.10f,1.36f,night);
        const float size=rf::mix(lensSize,std::max(lensSize,farSize),geometryHandoff);
        // Preserve the no-brake baseline as the lamp shrinks to a single pixel.
        const float coreGain=(rf::mix(2.85f,3.54f,night)+1.28f*rear.brake)*
            rf::mix(1.f,brakeGlowGain,rear.brake);
        auto core=colored(color,coreGain);
        core.a=std::min(.78f*strength,1.f);
        sceneSprites_.push_back({surface+normal*.025f,{},core,size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
    };
    if (authored) {
        const VehicleLampState state{rear.running>0.f,rear.brake>0.f};
        for (unsigned side=0;side<3;++side) {
            const auto& bank=art.rearBank(side,state);
            if (bank.intensity<=0.f) continue;
            const auto point=bank.position-V3{0,0,carSpec(art.model()).massCenter()};
            const auto axis=bank.type==gfx::LightType::Spot?bank.direction:V3{0,0,-1};
            const float size=std::clamp(std::sqrt(rf::length(bank.sourceSpan)*rf::length(bank.sourceCrossSpan))*1.7f,.072f,.208f);
            const float intact=side<2?art.lampOutput(damage,side,false,rear.lod):
                float(!damage.missing(art.brakes(rear.lod).onBumper?CrashPart::RearBumper:CrashPart::RearDeck));
            draw(point,axis,size,bank.color,intact*rf::clamp(bank.intensity/6.f));
        }
        return;
    }
    for (unsigned side=0;side<2;++side) {
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const float lensSize=std::clamp(1.70f*std::sqrt(lens.radius()*rf::length(lens.span)),.072f,.208f);
        const float signal=std::max(rf::mix(.15f,1.f,rear.running),rear.brake);
        draw(lens.position,lens.normal,lensSize,rearRed,signal*art.lampOutput(damage,side,false,rear.lod));
    }
}

void Scene::drawRearLightSpill(const RearLights& rear,float roadFilm,float fade,bool player) {
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const auto& spec=carSpec(art.model());
    const auto [ground,normal]=rearPlane(rear.wheels,rear.pose,spec.ride);
    const float blend=npcRearBankBlend(rear.distance,options_.localLights,!player && runtimeBudget_.active());
    if (!player && art.hasAuthoredLights()) {
        // Complement the near-field weight used in drawAuthoredLights.
        // Match the source through a real surface BRDF even when the mesh
        // has been culled. No point sprite is projected onto the pavement.
        if (blend<=0.f) return;
        const VehicleLampState state{rear.running>0.f,rear.brake>0.f};
        const auto chassis=rear.pose*rf::compose({0,0,-spec.massCenter()});
        for (unsigned side=0;side<3;++side) {
            const auto& bank=art.rearBank(side,state);
            if (bank.intensity<=0.f) continue;
            auto lamp=gfx::transformPunctual(bank,chassis);
            const auto mirror=rearMirror(lamp.position,rear.eye,ground,normal);
            const float reflected=npcMirrorReach(roadFilm,mirror.range);
            if (runtimeBudget_.active()) {
                // Bound broad or unlimited KHR sources while retaining
                // the specular receiver on the sloped road in wet weather.
                const float cap=runtimeBudget_.minimal()?5.f:8.f;
                lamp.radius=std::max(reflected,lamp.radius>0.f?std::min(lamp.radius,cap):cap);
                lamp.castShadow=false;
                lamp.fogScattering=0.f;
            } else if (lamp.radius>0.f) lamp.radius=std::max(lamp.radius,reflected);
            lamp.intensity*=blend*fade*rear.visibility;
            lamp.shadowId=(1ull<<60)|(std::uint64_t(rear.index)<<24)|std::uint64_t(side+1u);
            lamp.contactShadowReach=0.f;
            lamp.fogScattering*=1.f-smooth(36.f,129.f,rear.distance);
            renderer_.light(lamp);
        }
        return;
    }
    if (!player) {
        const auto view=rf::normalized(rear.eye-rf::transformPoint(rear.pose,{}));
        fade*=smooth(.01f,.4f,rf::dot(view,rf::transformVector(rear.pose,{0,0,-1})));
        if (fade<=0.f) return;
    }
    // A damp surface has scattered response. The legible red streak builds
    // as the water film becomes continuous and the brake optic grows brighter.
    const float reflection=roadFilm*(.34f+.66f*roadFilm);
    // A brake lamp also lights the dry aggregate and nearby bodywork. Let
    // roughness determine the highlight width rather than adding a decal.
    const bool refined=options_.geometry>=3u && options_.localLights>=3u;
    // Retain the shorter range only for diffuse spill on dry aggregate.
    const float local=rearReflectionReach(roadFilm);
    const float dry=refined?.126f*(1.f-reflection)*rearReflectionFade(rear.distance,local,local):0.f;
    const float brakeDry=player && !refined?.088f*(1.f-reflection):dry;
    const float running=player?rear.running:rf::mix(.15f,1.f,rear.running);
    const float flux=((player?4.1f:3.2f)*running*(dry+reflection)+
        (player?16.8f:10.7f)*rear.brake*(brakeDry+reflection))*rear.visibility*fade;
    if (flux<=0.f) return;
    const float detail=player?1.f:1.f-smooth(36.f,129.f,rear.distance);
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
        const float contour=player?1.f:options_.localLights?1.f-blend:0.f;
        strip.emit(lens,contour,[&](const BrakeLens::Patch& patch,unsigned id) {
            const auto centre=patch.point;
            const auto surface=art.deformedPoint(damage,centre);
            const auto position=rf::transformPoint(rear.pose,surface+lens.normal*.012f);
            const auto mirror=rearMirror(position,rear.eye,ground,normal);
            // Keep the optical axis fixed to the housing. A steep downward
            // spotlight and a 7.5 m cutoff used to pin bright circles to the bumper.
            // Leave headroom for the smooth inverse-square range rolloff around
            // the specular point. The shader traces the view ray to the finite
            // emitter per pixel, including across ripples and changes of grade.
            const float range=player?
                rf::mix(6.f,std::clamp(2.f+1.85f*mirror.range,8.f,78.f),rf::clamp(3.f*roadFilm)):
                std::max(6.f,npcMirrorReach(roadFilm,mirror.range));
            auto direction=rf::normalized(V3{lens.normal.x*.23f,-.062f+.12f*lens.normal.y,-1.f});
            if (damage.scarCount) {
                const auto bent=art.deformedPoint(damage,centre+direction*.16f)-surface;
                if (rf::dot(bent,bent)>.001f) direction=rf::normalized(bent);
            }
            auto spill=gfx::spotLightLumens(position,rf::transformVector(rear.pose,direction),flux*output*coupling*patch.weight,
                range,.31f,.98f,emission);
            spill.shadowId=(vehicleLightBase+std::uint64_t(rear.index)*12u+4u+side)|(std::uint64_t(id)<<52u);
            const auto span=[&](V3 v) {
                if (damage.scarCount) v=(art.deformedPoint(damage,centre+v)-art.deformedPoint(damage,centre-v))*.5f;
                return rf::transformVector(rear.pose,v);
            };
            spill.sourceSpan=span(patch.span);
            spill.sourceCrossSpan=span(patch.crossSpan);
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
        });
    }
}
}
