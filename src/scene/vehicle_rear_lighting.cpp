#include "scene.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"
#include "vehicle_rear_optics.hpp"

namespace relay {

using namespace scene_detail;

namespace {
constexpr Color rearRed{1.f,.042f,.018f,1.f};
}

void Scene::addNpcRearGlow(const RearLights& rear,const ViewBounds& view,float pixelsAtOneMetre,
                          float night,float fog,float reach) {
    if (rear.distance<=24.f || rear.distance>=npcRearRange(reach,fog)) return;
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
        const float strength=emission*output*facing*appearance*handoff;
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
    const float flux=(2.6f*rear.running*(dry+reflection)+
        (player?16.8f:10.7f)*rear.brake*(brakeDry+reflection))*rear.visibility*capacityFade;
    if (flux<=0.f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const float detail=player?1.f:1.f-smooth(36.f,129.f,rear.distance);
    // Hybrid reflections carry the lamp image. Add only its downward spill,
    // tapering the gain as the film becomes continuous. The resulting flux
    // remains monotone. Keep the full signal on the Basic fallback path.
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
        const auto surface=art.deformedPoint(damage,lens.position);
        // The wet reflection follows the actual lens height. Keep the centre
        // of the pool clear of the bumper on low and high-mounted lamp sets.
        const float height=surface.y+carSpec(art.model()).ride;
        // Keep brake spill attached to the bumper. A tail optic spreads light
        // over the nearby surface and gets wider as the brake element lights up.
        const float baseSlope=refined?std::clamp(height/rf::mix(3.2f,4.6f,rear.brake),.11f,.30f):.18f;
        const float spread=player?rear.brake:0.f;
        const float slope=rf::mix(baseSlope,std::clamp(height/1.82f,.24f,.50f),spread);
        auto direction=rf::normalized(V3{lens.normal.x*.24f,-slope+std::clamp(lens.normal.y,-.32f,.32f)*.18f,-1.f});
        if (damage.scarCount) {
            const auto bent=art.deformedPoint(damage,lens.position+direction*.16f)-surface;
            if (rf::dot(bent,bent)>.001f) direction=rf::normalized(bent);
        }
        const auto position=rf::transformPoint(rear.pose,surface+lens.normal*.038f);
        auto spill=gfx::spotLightLumens(position,rf::transformVector(rear.pose,direction),flux*output*coupling,
            rf::mix(7.5f,player?9.8f:13.3f,rear.brake),rf::mix(hybrid?.11f:.16f,.095f,spread),
            rf::mix(hybrid?.65f:.48f,hybrid?.77f:.64f,spread),emission);
        spill.shadowId=vehicleLightBase+std::uint64_t(rear.index)*12u+4u+side;
        spill.sourceRadiusMetres=std::max(.036f,lens.radius());
        spill.sourceSpan=rf::transformVector(rear.pose,lens.span)*detail;
        spill.sourceCrossSpan=rf::transformVector(rear.pose,lens.crossSpan)*detail;
        spill.contactShadowReach=spill.fogScattering=0.f;
        if (refined) {
            // Let water mist scatter a small share of this same red source.
            // Keep the immediate reflection steady under sampled lighting.
            spill.stableDirectLighting=player;
            spill.fogScattering=detail*roadFilm*rf::mix(.13f,.32f,rear.brake);
            spill.contactShadowReach=detail*.38f;
        }
        // The asphalt and objects use their own reflectance. No extra red overlay is painted on the road.
        renderer_.light(spill);
    }
}
}
