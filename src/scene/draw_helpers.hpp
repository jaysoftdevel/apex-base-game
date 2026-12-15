#pragma once

#include "geometry.hpp"

namespace relay::scene_detail {

inline constexpr float lightVisibility=640.f;
inline constexpr float streetLampVisibility=lightVisibility*3.f;
inline constexpr std::uint64_t vehicleLightBase=5100000u;

inline Mat4 turnX(float angle) { return rf::compose({}, {std::sin(angle*.5f),0,0,std::cos(angle*.5f)}); }

inline void submit(gfx::Renderer& renderer,gfx::MeshId mesh,const gfx::Material& material,const Mat4& basis,uint64_t id,
            bool captureInReflections=true) {
    renderer.submit({mesh,{},material,id,basis,captureInReflections});
}

inline float smooth(float from,float to,float x) {
    const float value=rf::clamp((x-from)/(to-from));
    return value*value*(3.f-2.f*value);
}

inline Color blend(Color a,Color b,float t) {
    return {rf::mix(a.r,b.r,t),rf::mix(a.g,b.g,t),rf::mix(a.b,b.b,t),1};
}

} // namespace relay::scene_detail
