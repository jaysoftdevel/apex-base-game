#pragma once

#include "draw_helpers.hpp"
#include "rain_streak.hpp"
#include "view_bounds.hpp"
#include "world_weather.hpp"

namespace relay::scene_detail {

inline constexpr unsigned minimalRainLimit=48;

// Three shallow layers share the existing depth-tested sprite stream. Each
// drop's path is a function of simulation time, including on paused frames.
// Check static cover per sprite without physics rays or per-drop frame history.
inline void appendMinimalRain(std::vector<gfx::ParticleSprite>& sprites,const ViewBounds& view,
                              const WeatherFrame& weather,V3 velocity,float exposure,float night,
                              const RainCover* cover=nullptr) {
    const float rain=rf::clamp(weather.rain)*rf::clamp(exposure);
    if (rain<=.001f) return;
    const float density=rain*float(minimalRainLimit);
    const float fade=smooth(0.f,.16f,rain);
    const V3 flow=weather.wind*.57f-velocity*.30f;
    const float drift=rf::dot(flow,view.right);
    const float approach=-rf::dot(flow,view.forward);
    const float fill=rf::mix(.66f,.105f,night);
    const unsigned count=static_cast<unsigned>(std::ceil(density));
    for (unsigned i=0;i<count;++i) {
        const float depth=std::array{4.3f,7.1f,10.6f}[i%3];
        const float halfHeight=depth*view.vertical,halfWidth=depth*view.horizontal;
        const float speed=10.4f+4.7f*random01(i+477u);
        // Keep the drop clock independent of FOV changes during a boost.
        const float duration=.90f*depth/speed;
        const double phase=weather.seconds/duration+random01(i+983u);
        const double cycle=std::floor(phase);
        const float age=static_cast<float>(phase-cycle);
        const float alpha=(.32f+.24f*rain)*fade*std::min(1.f,density-float(i))*
            smooth(0.f,.075f,age)*(1.f-smooth(.91f,1.f,age));
        if (alpha<=.001f) continue;
        // Re-seed only when a drop is invisible. The lateral component
        // spreads streaks from the vanishing point as road speed increases.
        const auto seed=i*17539u+static_cast<uint32_t>(static_cast<int64_t>(cycle));
        const float x=(random01(seed+1571u)*1.92f-.96f)*halfWidth;
        const float dx=std::clamp(drift+x/depth*approach,-12.f,12.f);
        const V3 fall=view.right*dx-view.up*(2.1f*halfHeight/duration);
        const V3 position=view.origin+view.forward*depth+view.right*x+fall*((age-.5f)*duration);
        const float size=halfHeight*(.0049f+.0021f*random01(i+271u));
        // A little extra fill toward the illuminated road keeps night
        // streaks readable without evaluating the lights for each pixel.
        const float energy=fill*(.75f+.47f*random01(i+149u))+.14f*night*age;
        const gfx::ParticleSprite drop{position,fall,{.81f*energy,.89f*energy,energy,alpha},size,0.f,.70f,.085f,0.f,
                                       gfx::ParticleStyle::PrelitRain,{}};
        if (!cover || !rainStreakBlocked(*cover,drop)) sprites.push_back(drop);
    }
}

} // namespace relay::scene_detail
