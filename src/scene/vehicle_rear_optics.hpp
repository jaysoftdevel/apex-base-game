#pragma once

#include <algorithm>
#include <frontier/math.hpp>

namespace relay::scene_detail {

inline float rearRamp(float start,float end,float value) {
    const float t=std::clamp((value-start)/(end-start),0.f,1.f);
    return t*t*(3.f-2.f*t);
}

// Light sprites already have a soft two-Gaussian profile. Broaden that
// profile around the player's LEDs without blurring the emissive mesh.
struct RearHalo {
    float brake,spread;
    float radius(float thickness) const {
        const float core=std::clamp(.047f+1.6f*thickness,.066f,.22f);
        return std::min(.30f,core*spread);
    }
};
inline RearHalo rearHalo(float brake,bool player) {
    return player?RearHalo{1.28f*brake,1.f+.72f*brake}:RearHalo{brake,1.f};
}

// Both sprites use the depth-tested light profile. Keep the wide lobe
// faint so amber spill doesn't wash out a brake lamp on the same cluster.
struct TurnHalo {
    float alpha,core,spread;
};
inline TurnHalo npcTurnHalo(float radius,float facing,float metres,float visibility) {
    const float alpha=visibility*rearRamp(.03f,.56f,facing)*rearRamp(.35f,3.8f,metres)*
        (1.f-rearRamp(82.f,108.f,metres));
    const float core=std::clamp(1.14f*radius,.078f,.14f);
    return {alpha,core,2.25f*core};
}

// Project the virtual image of the lamp through the eye onto the local
// road plane. The receiver shader still evaluates its own normal, water
// coverage and roughness. This point only bounds the light's influence.
struct RearMirror {
    rf::V3 point{};
    float range{};
};
inline RearMirror rearMirror(rf::V3 lens,rf::V3 eye,rf::V3 ground,rf::V3 normal) {
    const float h=rf::dot(lens-ground,normal),e=rf::dot(eye-ground,normal);
    if (h<=.003f || e<=.003f) return {lens,0.f};
    const auto image=lens-normal*(2.f*h);
    const auto hit=image+(eye-image)*(h/(h+e));
    return {hit,rf::length(hit-lens)};
}

inline float rearReflectionReach(float film) {
    return 1.5f*rf::mix(62.f,103.f,std::clamp(film,0.f,1.f));
}

inline float rearReflectionFade(float metres,float reach,float spareDistance) {
    // Fade over the whole added distance. Keep the spare bounded by the
    // horizon so a new car entering the queue cannot dim an existing one.
    const float approach=1.f-rearRamp(reach/1.5f,reach,metres);
    const float edge=std::min(reach,spareDistance);
    return std::min(approach,rearRamp(0.f,18.f,edge-metres));
}

inline float npcRearRange(float reach,float fog) {
    // Even the heavy-rain profile remains below the sea-fog transition.
    const float mist=rearRamp(.59f,.93f,fog);
    return rf::mix(std::max(reach,275.f),128.f,mist);
}

// A single visibility envelope drives real emissive triangles, unresolved
// optics and road illumination. The footprint shrinks with distance, then
// the outer part of the weather-dependent horizon blends to zero.
inline float npcRearVisibility(float metres,float fog,float reach) {
    const float horizon=npcRearRange(reach,fog);
    const float fade=1.f-rearRamp(.56f*horizon,horizon,metres);
    const float relative=metres/rf::mix(246.f,117.f,rearRamp(.59f,.93f,fog));
    return fade/(1.f+relative*relative);
}

inline float npcRearIntensity(float metres,float night,float fog,float reach,float brake) {
    const float signal=rf::mix(.98f,1.22f,night)+brake*rf::mix(.52f,.78f,night);
    return signal*npcRearVisibility(metres,fog,reach);
}

// A literal KHR emitter for every LED is useful up close. At traffic
// distances combine each bank while keeping its total light output.
inline float npcRearBankBlend(float metres,unsigned quality,bool compact=false) {
    // Use each fitted housing once on compact presets. This does not
    // affect the visible LED geometry, high stop or wet reflection fade.
    if (compact) return 1.f;
    const float near=11.f+3.f*float(quality);
    return rearRamp(near,near*2.f,metres);
}

inline float npcMirrorReach(float film,float mirrorDistance) {
    // The local light's influence volume must include the mirror point,
    // especially for a low cockpit camera. Only its culling range changes.
    // The receiver shader applies inverse square, Fresnel and roughness.
    return rearRamp(0.f,.06f,film)*(2.f+1.53f*mirrorDistance);
}

struct RearPlane { rf::V3 ground{},normal{}; };
template<class Wheels>
inline RearPlane rearPlane(const Wheels& wheels,const rf::Mat4& pose,float ride) {
    RearPlane plane;
    float support=0.f;
    for (unsigned j=2;j<wheels.size();++j) {
        const auto& wheel=wheels[j];
        const float weight=wheel.grounded?wheel.contactBlend*rf::clamp((wheel.normal.y-.55f)/.32f):0.f;
        plane.ground+=wheel.contact*weight;
        plane.normal+=wheel.normal*weight;
        support+=weight;
    }
    if (support>.01f) return {plane.ground/support,rf::normalized(plane.normal)};
    return {rf::transformPoint(pose,{0,-ride,0}),rf::normalized(rf::transformVector(pose,{0,1,0}))};
}

} // namespace relay::scene_detail
