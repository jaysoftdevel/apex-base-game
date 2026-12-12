#pragma once

#include "view_bounds.hpp"

namespace relay::scene_detail {

inline void drawIndustrialSmoke(gfx::Renderer& renderer,const ViewBounds& view,
                                std::span<const IndustrialChimney> chimneys,V3 wind,
                                float time,float viewDistance,unsigned particleQuality) {
    if (particleQuality==0 || chimneys.empty()) return;
    constexpr std::array emitterLimits{4u,6u,8u};
    constexpr std::array puffCounts{6u,7u,9u};
    const unsigned quality=std::min(particleQuality,3u)-1u;
    const unsigned budget=emitterLimits[quality],puffCount=puffCounts[quality];
    const float range=std::min(viewDistance,238.f+float(quality)*52.f);
    const float windSpeed=std::min(16.f,std::hypot(wind.x,wind.z));
    const auto breeze=rf::normalized(V3{wind.x+.10f,0,wind.z})*(windSpeed*.62f)+V3{.61f,0,.24f};
    struct Visible { const IndustrialChimney* source; float distance; };
    std::array<Visible,9> visible{};
    unsigned count=0;
    for (const auto& source:chimneys) {
        const auto axis=breeze*6.f+V3{0,source.masonry?24.f:19.f,0};
        const V3 extent{std::abs(axis.x)*.5f+6.f,axis.y*.5f+6.f,std::abs(axis.z)*.5f+6.f};
        if (!view.sees(source.outlet+axis*.5f,extent,range)) continue;
        const float distance=rf::distance(view.origin,source.outlet);
        if (distance>=range) continue;
        const auto where=std::upper_bound(visible.begin(),visible.begin()+count,distance,
            [](float candidate,const Visible& item) { return candidate<item.distance; });
        if (where==visible.begin()+budget+1u) continue;
        const unsigned next=std::min(budget+1u,count+1u);
        std::move_backward(where,visible.begin()+next-1u,visible.begin()+next);
        *where={&source,distance};
        count=next;
    }

    std::array<gfx::ParticleSprite,72> sprites{};
    unsigned submitted=0;
    if (count==0) return;
    const float edge=count>budget?visible[budget].distance:range;
    const float falloff=std::min(64.f,(edge-visible.front().distance)*.82f);
    for (const auto& item:std::span(visible).first(std::min(count,budget))) {
        const auto& source=*item.source;
        const float fade=falloff>.35f?rf::clamp((edge-item.distance)/falloff):
            rf::clamp((range-item.distance)/55.f);
        if (fade<=.015f) continue;
        for (unsigned puff=0;puff<puffCount;++puff) {
            const float phase=time*.139f+float(puff)/float(puffCount)+source.phase;
            const float age=phase-std::floor(phase);
            const float phaseAngle=float(puff)*2.39996f+source.phase*rf::pi*2.f;
            const auto displacement=V3{std::cos(phaseAngle),0,std::sin(phaseAngle)}*(age*1.65f);
            auto& sprite=sprites[submitted++];
            sprite.position=source.outlet+breeze*(6.f*age*age)+displacement+
                V3{0,(source.masonry?24.f:19.f)*age*(1.12f-.12f*age),0};
            sprite.velocity=breeze*(1.67f*age)+V3{0,source.masonry?3.3f:2.6f,0};
            sprite.color=source.masonry?Color{.34f,.34f,.35f,1}:Color{.62f,.65f,.65f,1};
            sprite.color.a=(source.masonry?.27f:.22f)*fade*std::sin(age*rf::pi)*
                rf::mix(1.f,.67f,age);
            sprite.size=rf::mix(source.radius*.85f,source.masonry?5.8f:4.7f,age);
            sprite.rotation=phaseAngle+age*.70f;
            sprite.stretch=.18f;
            sprite.softness=.88f;
            sprite.age=age;
            sprite.style=gfx::ParticleStyle::Smoke;
        }
    }
    if (submitted) renderer.particles(std::span(sprites).first(submitted));
}

} // namespace relay::scene_detail
