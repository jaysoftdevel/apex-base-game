#pragma once

#include "draw_helpers.hpp"
#include "vehicle.hpp"

namespace relay::scene_detail {

// Ambient fallback for presets without ambient occlusion. Keep the tread
// patch inside its physical footprint. Direct light uses the vehicle caster.
template<class Submit>
void vehicleContacts(const CarSpec& car,const Mat4& pose,const std::array<Wheel,4>& wheels,
                     const Damage& damage,gfx::MeshId mesh,uint64_t serial,float visibility,
                     float floorFallback,Submit&& submitPatch) {
    const auto patch=[&](unsigned slot,V3 origin,V3 x,V3 y,V3 z,float opacity) {
        if (visibility*opacity<.004f) return;
        gfx::Draw draw;
        draw.mesh=mesh;
        draw.objectId=serial+slot;
        draw.modelMatrix=Mat4{{x.x,x.y,x.z,0, y.x,y.y,y.z,0, z.x,z.y,z.z,0, origin.x,origin.y,origin.z,1}};
        draw.captureInReflections=draw.captureInProbes=false;
        auto& shade=draw.material;
        shade.albedo={0,0,0,visibility*opacity};
        shade.alphaMode=gfx::AlphaMode::Blend;
        // Suppress both diffuse and dielectric highlights in direct light.
        shade.metallic=shade.roughness=1.f;
        shade.indirectSpecular=0.f;
        shade.castShadow=shade.castLocalShadow=shade.receiveShadow=false;
        shade.temporalReactive=shade.doubleSided=true;
        shade.depthBias=2.f;
        submitPatch(draw);
    };

    const auto forward=rf::transformVector(pose,{0,0,1});
    const auto center=rf::transformPoint(pose,{0,0,-car.massCenter()});
    std::array<V3,4> contacts{};
    std::array<float,4> weights{};
    V3 offset{},normal{};
    float support=0.f;
    for (unsigned j=0;j<wheels.size();++j) {
        const auto& w=wheels[j];
        if (!w.grounded || w.normal.y<.34f ||
            damage.missing(static_cast<CrashPart>(unsigned(CrashPart::LeftFrontWheel)+j))) continue;
        const auto heading=rf::transformVector(pose,{std::sin(w.steer),0.f,std::cos(w.steer)});
        const auto side=rf::normalized(rf::cross(w.normal,heading));
        if (rf::length(side)<.89f) continue;
        const auto dir=rf::normalized(rf::cross(side,w.normal));
        // Project the rendered hub onto the suspension plane. The simulated
        // contact can be a physics tick ahead; raw damper load can pulse
        // between zero and several kN while the tread stays on the road.
        const auto hub=rf::transformPoint(pose,car.wheelMount(j)-V3{0,w.springLength,0});
        const float gap=rf::dot(hub-w.contact,w.normal);
        const auto contact=hub-w.normal*gap;
        const float weight=smooth(.03f,.74f,w.contactBlend)*(1.f-smooth(.025f,.105f,gap-car.radius(j<2)));
        if (weight<=0.f) continue;
        contacts[j]=contact;
        weights[j]=weight;
        offset+=(contact-center)*weight;
        normal+=w.normal*weight;
        support+=weight;
        const float radius=car.radius(j<2);
        // Half of the chord cut by a tyre compressed against the road.
        const float sag=std::clamp(w.deflection,0.f,radius*.15f);
        const float halfLength=std::sqrt(sag*(2.f*radius-sag))+.054f;
        patch(j,contact+w.normal*.023f,side*(car.tread(j<2)*.50f+.022f),w.normal,
            dir*halfLength,.44f*weight);
    }

    // One unloaded corner may not switch the whole floor on and off.
    // Always project the chassis center, even if the contact set changes.
    if (floorFallback<=0.f || support<=2.f) return;
    const auto y=rf::normalized(normal);
    const auto side=rf::normalized(rf::cross(y,forward));
    if (rf::length(side)<.89f) return;
    const auto dir=rf::normalized(rf::cross(side,y));
    const float height=-rf::dot(offset,y)/support;
    float deviation=0.f;
    for (unsigned j=0;j<wheels.size();++j) if (weights[j]>0.f)
        deviation=std::max(deviation,weights[j]*std::abs(rf::dot(contacts[j]-center,y)+height));
    // Reject a plane that could bridge a kerb, or float below a jumping car.
    const float confidence=smooth(2.f,3.f,support)*(1.f-smooth(.018f,.064f,deviation))*
        (1.f-smooth(.050f,.17f,height-car.ride));
    patch(4,center-y*(height-.020f),side*(car.width*.50f),y,dir*(car.length*.50f),.49f*confidence*floorFallback);
}

} // namespace relay::scene_detail
