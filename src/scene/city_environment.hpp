#pragma once

#include "draw_helpers.hpp"
#include "world_weather.hpp"

#include <cmath>

namespace relay::scene_detail {

struct CityLightLevels {
    float fixtures, streetLamps, headlamps, beamScattering;
};

inline float solarAirMass(float altitude) {
    // Kasten–Young relative optical air mass uses the apparent solar altitude in degrees.
    const float elevation=rf::clamp(altitude);
    const float degrees=std::asin(elevation)*(180.f/rf::pi);
    return 1.f/(elevation+.50572f*std::pow(degrees+6.07995f,-1.6364f));
}

inline CityLightLevels applyCityEnvironment(gfx::Environment& environment,const WeatherFrame& weather,
                                            const gfx::GraphicsSettings& graphics,gfx::EnvironmentId sunset,
                                            bool atmosphere,gfx::Quality clouds,bool distanceHaze,
                                            bool refinedLighting=false) {
    const V3 sun=weather.sunDirection();
    const float altitude=sun.y;
    const float day=smooth(-.11f,.32f,altitude);
    const float twilight=smooth(-.25f,-.045f,altitude)*(1.f-smooth(.035f,.27f,altitude));
    const float overcast=smooth(.27f,.96f,weather.cloud);
    const float seaMist=smooth(.17f,.91f,weather.fog);
    const float rain=smooth(.02f,.95f,weather.rain);
    const float poorVisibility=std::max(seaMist,.67f*rain);
    const float wetGround=smooth(.10f,.92f,weather.wetness);

    // Keep broad cloud extinction separate from wavelength-dependent clear-air absorption.
    const float path=std::max(0.f,solarAirMass(altitude)-1.f);
    const float aerosolDepth=.016f+.043f*seaMist+.014f*rain;
    environment.sunColor={std::exp(-(.035f+aerosolDepth)*path),std::exp(-(.068f+aerosolDepth)*path),
        std::exp(-(.139f+aerosolDepth)*path),1.f};
    const float solarVisibility=smooth(-.010f,.041f,altitude);
    const float cloudTransmission=std::exp(-2.60f*overcast);
    const float mistTransmission=std::exp(-1.65f*seaMist-.46f*rain);
    environment.sunDirection=sun;
    environment.sunIntensity=2.64f*solarVisibility*cloudTransmission*mistTransmission;
    environment.sunAngularRadius=rf::mix(.00465f,.064f,std::max({overcast,.74f*seaMist,.53f*rain}));
    environment.explicitSunDisc=true;
    const float shadowReach=std::array{0.f,78.f,122.f,150.f,195.f}[unsigned(graphics.shadows)];
    const float clearShadowReach=shadowReach*(1.f+.30f*(1.f-smooth(.10f,.48f,altitude)));
    environment.shadowDistance=clearShadowReach*(1.f-.23f*std::max(overcast,.77f*poorVisibility));

    // Diffuse sky light survives cloud cover. Wet ground absorbs more diffuse light
    // while the existing material pipeline handles the stronger grazing reflections.
    const Color clearSky=blend({.031f,.050f,.092f,1.f},{.426f,.552f,.724f,1.f},day);
    const Color cloudSky=blend({.021f,.046f,.064f,1.f},{.291f,.349f,.438f,1.f},day);
    const float diffuseCloud=std::max(overcast,.70f*seaMist);
    const Color sky=blend(blend(clearSky,{.098f,.150f,.276f,1.f},twilight*.65f),cloudSky,diffuseCloud);
    const float cloudTwilight=diffuseCloud*smooth(-.32f,-.085f,altitude)*(1.f-smooth(.03f,.24f,altitude));
    environment.skyColor=blend(sky,{.088f,.109f,.138f,1.f},.67f*cloudTwilight);
    const Color dryBounce=blend({.044f,.054f,.071f,1.f},{.229f,.210f,.188f,1.f},day);
    const Color wetBounce=blend({.029f,.038f,.054f,1.f},{.120f,.124f,.133f,1.f},day);
    environment.groundColor=blend(dryBounce,wetBounce,wetGround);
    environment.ambientIntensity=(rf::mix(.56f,.82f,day)+.11f*diffuseCloud*day+.076f*twilight)*
        (1.f-.09f*std::max(rain,wetGround*overcast));

    // Each image fades to procedural sky at the exchange elevation. The analytical sun
    // continues moving through the transition while the daylight photograph stays oriented.
    constexpr float panoramaExchange=.245f;
    const float panoramaVisibility=(1.f-.96f*overcast)*(1.f-.82f*poorVisibility);
    if (sunset.value && altitude<panoramaExchange) {
        environment.image=sunset;
        const float weight=smooth(-.22f,-.024f,altitude)*
            (1.f-smooth(.09f,panoramaExchange,altitude))*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.69f*weight:0.f;
        environment.imageLightingWeight=.56f*weight;
        environment.imageRotation=-std::atan2(sun.z,sun.x);
    } else {
        const float weight=smooth(panoramaExchange,.51f,altitude)*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.68f*weight:0.f;
        environment.imageLightingWeight=.61f*weight;
        environment.imageRotation=.66f;
    }

    const float fogScale=graphics.fogDensity/.015f;
    environment.fogDensity=distanceHaze?rf::clamp(fogScale*(.051f+.37f*poorVisibility)):0.f;
    environment.storm=std::max(.88f*seaMist,.52f*rain);
    const float hazeHeight=rf::mix(134.f,19.f,std::max(seaMist,.71f*rain));
    const float verticalScale=graphics.fogHeightFalloff>0.f?
        std::max(1.f,hazeHeight*.12f/graphics.fogHeightFalloff):1.e5f;
    // Beer–Lambert extinction for the clear air plus rain or low coastal mist.
    const float dryExtinction=rf::mix(.000143f,.000088f,day)+.00015f*overcast;
    const float weatherExtinction=std::max(.00305f*seaMist,.00128f*rain);
    const bool scattering=distanceHaze || graphics.volumetricFog!=gfx::Quality::Off;
    const Color airTint=blend({.32f,.45f,.68f,1.f},{.67f,.755f,.88f,1.f},day);
    const Color clearAir=blend(airTint,{.88f,.51f,.36f,1.f},twilight*.62f);
    const Color cloudTint=blend({.19f,.42f,.49f,1.f},{.59f,.64f,.71f,1.f},day);
    environment.aerial={scattering?std::min(.25f,fogScale*(dryExtinction+weatherExtinction)):0.f,
        1.f,verticalScale,blend(clearAir,cloudTint,std::max(overcast,.86f*seaMist)),
        rf::mix(.77f,.52f,day)*(1.f-.26f*twilight-.12f*rain)};
    const float atmosphericGlow=std::max(.78f*seaMist,.64f*rain);
    environment.bloomScale=rf::mix(.86f,.69f,day)*(1.f-.25f*atmosphericGlow);
    environment.diffuseIrradiance.strength=rf::mix(.99f,.098f,day)*(1.f-.13f*wetGround)*
        (1.f+.17f*overcast+.09f*twilight);

    environment.atmosphere.time=float(weather.seconds);
    environment.atmosphere.enabled=atmosphere;
    environment.atmosphere.clouds=atmosphere?clouds:gfx::Quality::Off;
    environment.atmosphere.cloudCoverage=weather.cloud;
    environment.atmosphere.cloudDensity=rf::mix(.52f,1.31f,overcast)*(.46f+.54f*day+.24f*twilight);
    environment.atmosphere.cloudBase=rf::mix(225.f,95.f,overcast);
    environment.atmosphere.cloudThickness=rf::mix(55.f,101.f,overcast);
    environment.atmosphere.turbidity=1.85f+1.6f*seaMist+.50f*overcast+.46f*twilight;
    environment.atmosphere.wind=weather.wind;
    environment.rainIntensity=rain;
    // Let night streets keep their natural brightness relative to light sources.
    environment.exposureKey=rf::mix(.128f,.17f,day);
    const float clearSkyVisibility=(1.f-smooth(.22f,.65f,weather.cloud))*(1.f-smooth(.07f,.47f,weather.fog))*(1.f-rain);
    const float nightVisibility=1.f-smooth(-.32f,-.135f,altitude);
    environment.stars.intensity=.36f*nightVisibility*clearSkyVisibility;
    environment.stars.enabled=environment.stars.intensity>.001f;
    if (environment.stars.enabled) environment.stars.orientation=weather.starOrientation();
    environment.moon.direction=weather.moonDirection();
    const float moonHeight=smooth(.008f,.13f,environment.moon.direction.y);
    const float lunarContrast=1.f-smooth(-.23f,-.075f,altitude);
    environment.moon.intensity=1.26f*moonHeight*lunarContrast*clearSkyVisibility;

    if (refinedLighting) {
        // A brighter direct component over cooler skylight separates sunlit faces
        // from the shadows. Keep the diffuse cover when the sun is obscured.
        const float clear=cloudTransmission*mistTransmission;
        const float directional=day*clear;
        const float lowSun=solarVisibility*(1.f-smooth(.06f,.46f,altitude))*clear;
        environment.sunIntensity*=1.f+.115f*directional;
        environment.ambientIntensity*=1.f-.125f*directional;
        environment.skyColor=blend(environment.skyColor,{.32f,.48f,.735f,1.f},.33f*directional);
        environment.groundColor=blend(environment.groundColor,{.31f,.176f,.104f,1.f},
            .34f*lowSun*(1.f-.69f*wetGround));
        if (graphics.shadows==gfx::Quality::Ultra)
            environment.shadowDistance=std::min(250.f,environment.shadowDistance*(1.f+.105f*directional));

        // In the blue hour the street-level irradiance and the sun overlap.
        // Fade reflected shop and lamp light later than the bright upper sky.
        const float night=1.f-smooth(-.23f,-.015f,altitude);
        environment.diffuseIrradiance.strength*=1.f+.21f*twilight+.105f*night;
        environment.skyColor=blend(environment.skyColor,{.037f,.068f,.135f,1.f},
            night*(.47f+.12f*clearSkyVisibility*moonHeight));
        environment.imageLightingWeight*=1.f+.12f*(1.f-overcast);
        environment.exposureKey*=1.f+.052f*night;
        // A thin layer of clear-air aerosols near the road separates distant
        // rooflines without flattening nearby asphalt. Leave fog-off at zero.
        if (scattering) {
            const float aerosol=rf::mix(.000095f,.000072f,day)*clear;
            environment.aerial.extinctionPerMetre=std::min(.25f,
                environment.aerial.extinctionPerMetre+fogScale*aerosol);
            environment.aerial.scaleHeightMetres*=1.f-.24f*clear;
            environment.aerial.albedo=blend(environment.aerial.albedo,{.95f,.61f,.38f,1.f},.35f*lowSun);
        }
        if (atmosphere && lowSun>0.f) {
            environment.horizonGlowDirection=rf::normalized(V3{sun.x,0.f,sun.z});
            environment.horizonGlow=colored({.124f,.052f,.018f,1.f},lowSun);
        }
    }

    const float dimSky=1.f-smooth(-.015f,.37f,altitude);
    const float visibility=std::max({dimSky,.88f*poorVisibility,.76f*overcast});
    return {
        rf::clamp(.065f+.935f*dimSky+.27f*overcast+.20f*poorVisibility),
        smooth(.11f,.91f,visibility),
        rf::mix(.005f,1.f,smooth(.10f,.88f,visibility)),
        .18f*std::max(seaMist,.52f*rain)
    };
}

} // namespace relay::scene_detail
