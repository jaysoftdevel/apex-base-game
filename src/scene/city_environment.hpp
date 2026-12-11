#pragma once

#include "draw_helpers.hpp"
#include "world_weather.hpp"

namespace relay::scene_detail {

struct CityLightLevels {
    float fixtures, streetLamps, headlamps, beamScattering;
};

inline CityLightLevels applyCityEnvironment(gfx::Environment& environment,const WeatherFrame& weather,
                                            const gfx::GraphicsSettings& graphics,gfx::EnvironmentId sunset,
                                            bool atmosphere,gfx::Quality clouds,bool showStars,bool distanceHaze) {
    const V3 sun=weather.sunDirection();
    const float altitude=sun.y;
    const float day=smooth(-.15f,.31f,altitude);
    const float afterglow=smooth(-.27f,-.062f,altitude)*(1.f-smooth(.032f,.28f,altitude));
    const float overcast=smooth(.27f,.96f,weather.cloud);
    const float seaMist=smooth(.17f,.91f,weather.fog);
    const float rain=smooth(.02f,.95f,weather.rain);
    const float poorVisibility=std::max(seaMist,.67f*rain);

    // At low elevation the longer optical path preferentially removes blue and green light.
    const float elevation=std::max(0.f,altitude);
    const float path=std::max(0.f,1.f/std::sqrt(elevation*elevation+.0144f)-1.f);
    const Color sunThroughAir{std::exp(-.10f*path),std::exp(-.19f*path),std::exp(-.34f*path),1.f};
    environment.sunColor=blend(sunThroughAir,{.94f,.97f,1.f,1.f},overcast*.64f);
    const float horizon=smooth(-.011f,.103f,altitude);
    const float directVisibility=std::max(overcast,.77f*seaMist);
    const float directTransmission=rf::mix(1.f,.079f,directVisibility);
    environment.sunDirection=sun;
    environment.sunIntensity=2.77f*horizon*directTransmission;
    environment.sunAngularRadius=rf::mix(.00465f,.067f,directVisibility);
    environment.shadowDistance=graphics.shadows==gfx::Quality::Low?78.f:
        rf::mix(122.f,163.f,1.f-smooth(.10f,.48f,altitude));

    const Color drySky=blend({.072f,.104f,.167f,1.f},{.46f,.58f,.72f,1.f},day);
    const Color cloudSky=blend({.109f,.118f,.141f,1.f},{.34f,.39f,.46f,1.f},day);
    environment.skyColor=blend(blend(drySky,{.101f,.154f,.255f,1.f},afterglow*.69f),
        cloudSky,std::max(overcast,.73f*seaMist));
    environment.groundColor=blend({.106f,.112f,.122f,1.f},{.263f,.232f,.198f,1.f},day);
    environment.ambientIntensity=rf::mix(.85f,.74f,day)+.14f*overcast*day;

    // Each image fades to procedural sky at the exchange elevation. The analytical sun
    // continues moving through the transition while the daylight photograph stays oriented.
    constexpr float panoramaExchange=.245f;
    const float panoramaVisibility=(1.f-.90f*overcast)*(1.f-.75f*poorVisibility);
    if (sunset.value && altitude<panoramaExchange) {
        environment.image=sunset;
        const float weight=smooth(-.22f,-.024f,altitude)*
            (1.f-smooth(.09f,panoramaExchange,altitude))*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.78f*weight:0.f;
        environment.imageLightingWeight=.74f*weight;
        environment.imageRotation=-std::atan2(sun.z,sun.x);
    } else {
        const float weight=smooth(panoramaExchange,.51f,altitude)*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.72f*weight:0.f;
        environment.imageLightingWeight=.65f*weight;
        environment.imageRotation=.66f;
    }

    const float fogScale=graphics.fogDensity/.015f;
    environment.fogDensity=distanceHaze?rf::clamp(fogScale*(.085f+.46f*poorVisibility)):0.f;
    environment.storm=std::max(.88f*seaMist,.52f*rain);
    const float hazeHeight=rf::mix(106.f,19.f,std::max(seaMist,.68f*rain));
    const float verticalScale=graphics.fogHeightFalloff>0.f?
        std::max(1.f,hazeHeight*.12f/graphics.fogHeightFalloff):1.e5f;
    const float dryExtinction=.00020f+.00018f*overcast;
    const float weatherExtinction=std::max(.0039f*seaMist,.00108f*rain);
    const bool scattering=distanceHaze || graphics.volumetricFog!=gfx::Quality::Off;
    const Color airTint=blend({.66f,.73f,.81f,1.f},{.57f,.62f,.69f,1.f},std::max(overcast,.86f*seaMist));
    environment.aerial={scattering?std::min(.25f,fogScale*(dryExtinction+weatherExtinction)):0.f,
        1.f,verticalScale,airTint,rf::mix(.43f,.86f,std::max(poorVisibility,1.f-day))};
    environment.bloomScale=rf::mix(.86f,.67f,std::max(.55f*rain,.72f*(1.f-day)));

    environment.atmosphere.time=float(weather.seconds);
    environment.atmosphere.enabled=atmosphere;
    environment.atmosphere.clouds=atmosphere?clouds:gfx::Quality::Off;
    environment.atmosphere.cloudCoverage=weather.cloud;
    environment.atmosphere.cloudDensity=rf::mix(.54f,1.33f,overcast)*(.46f+.54f*day+.24f*afterglow);
    environment.atmosphere.cloudBase=rf::mix(225.f,95.f,overcast);
    environment.atmosphere.cloudThickness=rf::mix(55.f,101.f,overcast);
    environment.atmosphere.turbidity=1.85f+1.6f*seaMist+.50f*overcast+.46f*afterglow;
    environment.atmosphere.wind=weather.wind;
    environment.stars.enabled=atmosphere && showStars;
    environment.stars.intensity=.61f*(1.f-.94f*overcast)*(1.f-.92f*afterglow)*(1.f-.88f*seaMist);

    const float dimSky=1.f-smooth(.039f,.40f,altitude);
    const float visibility=std::max({dimSky,.88f*poorVisibility,.76f*overcast});
    return {
        rf::clamp(.065f+.935f*dimSky+.27f*overcast+.20f*poorVisibility),
        smooth(.11f,.91f,visibility),
        rf::mix(.005f,1.f,smooth(.10f,.88f,visibility)),
        rf::mix(.016f,.58f,std::max(seaMist,.72f*rain))
    };
}

} // namespace relay::scene_detail
