#pragma once

#include "scene/wet_reflections.hpp"
#include "world_weather.hpp"
#include <sstream>

namespace relay {
template<class Check>
void verifyWetPersistence(Check check,WeatherSurface& ground) {
    // Same saved storm ending at noon and midnight, independent of the
    // platform's distribution of random weather events.
    auto clearing=[&](unsigned hour) {
        std::stringstream save;
        save<<hour*WorldWeather::dayDuration/24.<<" 0 0 190 "<<unsigned(Weather::HeavyRain)
            <<' '<<unsigned(Weather::Clear)<<" 0.98 "<<std::mt19937{49u};
        WorldWeather forecast(3u);
        check(forecast.read(save),"Could not load a clearing storm");
        return forecast;
    };
    auto day=clearing(12),night=clearing(0),fast=day,slow=day;
    day.advance(18.);
    const auto stopped=day.sample();
    check(stopped.rain==0.f && stopped.wetness>.82f,
        "A clearing sky drained the pavement during the weather transition");
    day.advance(42.);
    night.advance(60.);
    const auto retained=day.sample();
    check(retained.wetness>.49f && retained.wetness<stopped.wetness &&
        night.sample().wetness>retained.wetness+.05f,
        "Standing water must survive the rain and evaporate faster in direct sun");
    for (unsigned i=0;i<7200;++i) fast.advance(1./120.);
    for (unsigned i=0;i<600;++i) slow.advance(.1);
    check(std::abs(fast.sample().wetness-retained.wetness)<.001f &&
        std::abs(slow.sample().wetness-retained.wetness)<.001f,
        "Drying changed with the frame rate");
    std::stringstream save;
    save.precision(17);
    day.write(save);
    WorldWeather restored(0);
    check(restored.read(save) && restored.sample().wetness==retained.wetness,
        "Restoring a session lost the retained road water");
    restored.advance(125.);
    check(restored.sample().wetness==0.f,"Pavement must fully dry after sustained sunshine");

    auto raining=retained;
    raining.rain=1.f;
    const scene_detail::WetSurfaceFilm active(retained.wetness,1.f,true),calm(retained.wetness,0.f,true);
    check(calm.pools>.45f && calm.asphalt==active.asphalt && calm.paving==active.paving &&
        calm.pools==active.pools && calm.rippleStrength(5.f)<active.rippleStrength(5.f),
        "Stopping the drops should calm the water without removing reflections");
    ground.setWeather(raining);
    const auto wet=ground.outdoorContact({});
    ground.setWeather(retained);
    const auto damp=ground.outdoorContact({});
    check(wet.waterDepth==damp.waterDepth && damp.waterDepth>.00014f && wet.grip==damp.grip,
        "Tire depth and grip must follow retained water after rain");
#ifndef NDEBUG
    WorldWeather preview(56u,12.),live=preview;
    preview.setDebugWeather(Weather::HeavyRain);
    preview.setDebugWeather(Weather::Clear);
    check(preview.sample().rain==0.f && preview.sample().wetness==1.f,
        "Changing the preview to clear skies instantly dried the street");
    preview.advance(15.);
    const auto residual=preview.sample().wetness;
    preview.setDebugWeather(std::nullopt);
    check(residual<1.f && residual>.8f && preview.sample().wetness==residual,
        "Returning to the live forecast lost the drying preview");
    preview.advance(15.);
    live.advance(30.);
    std::ostringstream a,b;
    preview.write(a);
    live.write(b);
    check(preview.sample().wetness<residual && a.str()==b.str(),
        "Preview water must keep drying without altering the saved timeline");
#endif
}
}
