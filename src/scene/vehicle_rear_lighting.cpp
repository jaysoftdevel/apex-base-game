#include "scene.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"

namespace relay {

using namespace scene_detail;

namespace {
constexpr Color rearRed{1.f,.042f,.018f,1.f};
}

void Scene::addNpcRearGlow(const RearLights& rear,const ViewBounds& view,float pixelsAtOneMetre,float night,float reach) {
    if (rear.distance<=18.f || rear.distance>=reach) return;
    const float relative=rear.distance/rf::mix(365.f,480.f,night);
    const float rangeFade=1.f-smooth(reach*.76f,reach,rear.distance);
    const float signal=.84f*rear.running*night+rear.brake*rf::mix(.43f,.82f,night);
    const float emission=signal*rear.visibility*rangeFade/(1.f+relative*relative);
    if (emission<.003f) return;
    const float appearance=smooth(18.f,54.f,rear.distance);
    const float geometryHandoff=smooth(96.f,148.f,rear.distance);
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
        const float size=std::clamp(1.37f*std::sqrt(radius*rf::length(lens.span)),.045f,.148f);
        // The small emitter takes over as the physical lens becomes subpixel.
        // The renderer integrates that emitter across the pixel footprint.
        const float unresolved=1.f-smooth(.72f,1.9f,size*.51f*pixelsAtOneMetre/depth);
        const float strength=emission*output*facing*appearance*std::max(unresolved,geometryHandoff);
        if (strength<.003f) continue;
        auto core=colored(rearRed,rf::mix(1.48f,1.90f,night)+1.16f*rear.brake);
        core.a=std::min(strength,.68f);
        lightSprites_.push_back({surface+normal*.025f,{},core,size,0.f,0.f,.031f,0.f,gfx::ParticleStyle::Light,{}});
    }
}

void Scene::drawRearLightSpill(const RearLights& rear,float roadFilm,float capacityFade,bool player) {
    // A damp surface has scattered response. The legible red streak builds
    // as the water film becomes continuous and the brake optic grows brighter.
    const float reflection=roadFilm*(.34f+.66f*roadFilm);
    const float flux=(2.6f*rear.running+10.7f*rear.brake)*reflection*rear.visibility*capacityFade;
    if (flux<.15f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    const float detail=player?1.f:1.f-smooth(24.f,86.f,rear.distance);
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        if (output*flux<.15f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const auto surface=art.deformedPoint(damage,lens.position);
        auto direction=rf::normalized(V3{lens.normal.x*.24f,-.18f+std::clamp(lens.normal.y,-.32f,.32f)*.18f,-1.f});
        if (damage.scarCount) {
            const auto bent=art.deformedPoint(damage,lens.position+direction*.16f)-surface;
            if (rf::dot(bent,bent)>.001f) direction=rf::normalized(bent);
        }
        const auto position=rf::transformPoint(rear.pose,surface+lens.normal*.038f);
        auto spill=gfx::spotLightLumens(position,rf::transformVector(rear.pose,direction),flux*output,
            rf::mix(7.5f,13.3f,rear.brake),.16f,.48f,rearRed);
        spill.shadowId=vehicleLightBase+std::uint64_t(rear.index)*12u+4u+side;
        spill.sourceRadiusMetres=std::max(.036f,lens.radius());
        spill.sourceSpan=rf::transformVector(rear.pose,lens.span)*detail;
        spill.sourceCrossSpan=rf::transformVector(rear.pose,lens.crossSpan)*detail;
        spill.contactShadowReach=spill.fogScattering=0.f;
        // The asphalt and objects use their own reflectance. No extra red overlay is painted on the road.
        renderer_.light(spill);
    }
}
}
