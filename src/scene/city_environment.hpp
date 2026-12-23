#pragma once

#include "draw_helpers.hpp"
#include "world_weather.hpp"
#include "frontier/detail/sky_clouds.hpp"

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
                                            bool refinedLighting=false,V3 eye={}) {
    environment.horizonGlow={0.f,0.f,0.f,1.f};
    const V3 sun=weather.sunDirection();
    const float altitude=sun.y;
    const float day=smooth(-.11f,.32f,altitude);
    const float twilight=smooth(-.25f,-.045f,altitude)*(1.f-smooth(.035f,.27f,altitude));
    const float overcast=smooth(.27f,.96f,weather.cloud);
    const float seaMist=smooth(.17f,.91f,weather.fog);
    const float rain=smooth(.02f,.95f,weather.rain);
    const float poorVisibility=std::max(seaMist,.67f*rain);
    // A depth tap can see the same wheel or sill at several discrete
    // distances across the reflected beam. Once a film forms, keep
    // mapped shadows and the vehicle's tyre/underbody patches, but
    // skip this second screen-space approximation of their occlusion.
    if (weather.wetness>.012f || weather.rain>.015f)
        environment.contactShadows=false;
    const float wetGround=smooth(.10f,.92f,weather.wetness);

    // Keep broad cloud extinction separate from wavelength-dependent clear-air absorption.
    const float path=std::max(0.f,solarAirMass(altitude)-1.f);
    const float aerosolDepth=.016f+.043f*seaMist+.014f*rain;
    environment.sunColor={std::exp(-(.035f+aerosolDepth)*path),std::exp(-(.068f+aerosolDepth)*path),
        std::exp(-(.139f+aerosolDepth)*path),1.f};
    const float solarVisibility=smooth(-.010f,.041f,altitude);
    // At total cover the irradiance is diffuse. Leaving even a weak point
    // emitter produces a bright sun streak on glossy puddles in heavy rain.
    const float cloudTransmission=std::exp(-2.60f*overcast)*(1.f-smooth(.64f,.89f,weather.cloud));
    const float mistTransmission=std::exp(-1.65f*seaMist-.46f*rain);
    environment.sunDirection=sun;
    environment.sunIntensity=2.64f*solarVisibility*cloudTransmission*mistTransmission;
    environment.sunAngularRadius=rf::mix(.00465f,.064f,std::max({overcast,.74f*seaMist,.53f*rain}));
    environment.explicitSunDisc=true;
    const float shadowReach=std::array{0.f,94.f,144.f,184.f,235.f}[unsigned(graphics.shadows)];
    const float clearShadowReach=shadowReach*(1.f+.30f*(1.f-smooth(.10f,.48f,altitude)));
    environment.shadowDistance=std::min(250.f,clearShadowReach*(1.f-.23f*std::max(overcast,.77f*poorVisibility)));

    // Diffuse sky light survives cloud cover. Wet ground absorbs more diffuse light
    // while the existing material pipeline handles the stronger grazing reflections.
    const Color clearSky=blend({.008f,.016f,.034f,1.f},{.426f,.552f,.724f,1.f},day);
    const Color cloudSky=blend({.006f,.012f,.021f,1.f},{.291f,.349f,.438f,1.f},day);
    const float diffuseCloud=std::max(overcast,.70f*seaMist);
    const Color sky=blend(blend(clearSky,{.098f,.150f,.276f,1.f},twilight*.65f),cloudSky,diffuseCloud);
    const float cloudTwilight=diffuseCloud*smooth(-.32f,-.085f,altitude)*(1.f-smooth(.03f,.24f,altitude));
    environment.skyColor=blend(sky,{.088f,.109f,.138f,1.f},.67f*cloudTwilight);
    const Color dryBounce=blend({.024f,.031f,.045f,1.f},{.229f,.210f,.188f,1.f},day);
    const Color wetBounce=blend({.014f,.019f,.029f,1.f},{.120f,.124f,.133f,1.f},day);
    environment.groundColor=blend(dryBounce,wetBounce,wetGround);
    environment.ambientIntensity=(rf::mix(.47f,.82f,day)+.11f*diffuseCloud*day+.076f*twilight)*
        (1.f-.09f*std::max(rain,wetGround*overcast));

    // Each image fades to procedural sky at the exchange elevation. The analytical sun
    // continues moving through the transition while the daylight photograph stays oriented.
    constexpr float panoramaExchange=.245f;
    const float panoramaVisibility=(1.f-.96f*overcast)*(1.f-.82f*poorVisibility);
    if (sunset.value && altitude<panoramaExchange) {
        environment.image=sunset;
        const float weight=smooth(-.22f,-.024f,altitude)*
            (1.f-smooth(.09f,panoramaExchange,altitude))*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.04f*weight:0.f;
        environment.imageLightingWeight=.56f*weight;
        environment.imageRotation=-std::atan2(sun.z,sun.x);
    } else {
        const float weight=smooth(panoramaExchange,.51f,altitude)*panoramaVisibility;
        environment.imageBackgroundWeight=atmosphere?.12f*weight:0.f;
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
        rf::mix(.96f,.52f,day)*(1.f-.26f*twilight-.12f*rain)};
    const float atmosphericGlow=std::max(.78f*seaMist,.64f*rain);
    environment.bloomScale=(refinedLighting?rf::mix(1.78f,1.05f,day)+.14f*twilight:
        rf::mix(1.32f,.82f,day))*(1.f+rf::mix(.20f,-.25f,day)*atmosphericGlow);
    environment.diffuseIrradiance.strength=rf::mix(.99f,.098f,day)*(1.f-.13f*wetGround)*
        (1.f+.17f*overcast+.09f*twilight);

    environment.atmosphere.time=float(weather.seconds);
    environment.atmosphere.enabled=atmosphere;
    environment.atmosphere.clouds=atmosphere?clouds:gfx::Quality::Off;
    environment.atmosphere.cloudCoverage=weather.cloud;
    environment.atmosphere.cloudDensity=rf::mix(.72f,1.38f,overcast);
    environment.atmosphere.cloudBase=rf::mix(225.f,95.f,overcast);
    environment.atmosphere.cloudThickness=rf::mix(55.f,101.f,overcast);
    environment.atmosphere.turbidity=1.85f+1.6f*seaMist+.50f*overcast+.46f*twilight;
    // Shaders use velocity times elapsed time to reconstruct cloud travel.
    // Keep a steady prevailing flow and a bounded displacement from surface
    // gusts, even several hours into a saved career or during a forecast change.
    constexpr V3 prevailing{2.72f,0.f,-2.16f};
    environment.atmosphere.wind=prevailing+(weather.wind-prevailing)*
        (1.f/(1.f+.065f*environment.atmosphere.time));
    environment.rainIntensity=rain;
    // Let night streets keep their natural brightness relative to light sources.
    environment.exposureKey=rf::mix(.128f,.17f,day);
    // Keep room for sunlit paint and wet highlights as the sky brightens.
    // The bias is outside the adaptation loop, including with a fixed exposure.
    const float brightSky=smooth(.018f,.39f,altitude);
    // The ground can still be wet after the cloud deck breaks. Never use
    // wetness to darken the sun or to add fog. A setting sun warms the
    // image only while there is directional light left to scatter.
    const float gradeDay=smooth(-.035f,.09f,altitude);
    const float lowSun=solarVisibility*(1.f-smooth(.11f,.46f,altitude))*cloudTransmission*mistTransmission;
    environment.daylightGrade={gradeDay*(refinedLighting?1.f:.82f),wetGround,lowSun,
                               refinedLighting?1.f:.68f};
    environment.exposureBiasEV=-brightSky*(.19f+.095f*wetGround+.045f*overcast);
    environment.bloomScale*=1.f-brightSky*(.21f+.16f*wetGround);
    // Keep the shadows under overcast skies, without a uniform white veil.
    environment.ambientIntensity*=1.f-.105f*brightSky*diffuseCloud;
    environment.aerial.albedo=blend(environment.aerial.albedo,{.44f,.53f,.65f,1.f},
        brightSky*(.24f+.28f*poorVisibility));
    const float clearSkyVisibility=(1.f-smooth(.22f,.65f,weather.cloud))*(1.f-smooth(.07f,.47f,weather.fog))*(1.f-rain);
    const float nightVisibility=1.f-smooth(-.32f,-.135f,altitude);
    environment.stars.intensity=.90f*nightVisibility*clearSkyVisibility;
    environment.stars.enabled=environment.stars.intensity>.001f;
    if (environment.stars.enabled) environment.stars.orientation=weather.starOrientation();
    environment.moon.direction=weather.moonDirection();
    const float moonHeight=smooth(.008f,.13f,environment.moon.direction.y);
    const float lunarContrast=1.f-smooth(-.23f,-.075f,altitude);
    environment.moon.angularRadius=.0059f;
    environment.moon.intensity=1.56f*moonHeight*lunarContrast*clearSkyVisibility;
    // Evaluate the visible cloud field at the solar bearing once per frame.
    // Direct light, specular, fog, shadows and flare all see the same sunlight.
    if (environment.sunIntensity>0.f && environment.atmosphere.clouds!=gfx::Quality::Off)
        environment.sunIntensity*=.12f+.88f*gfx::cloudTransmission(environment,sun,eye);
    // Moon occlusion is spatial in the sky shader. Only use its transmittance for
    // diffuse fill and star contrast so cloud edges can cross the lunar disc.
    float moonlight=moonHeight*lunarContrast*clearSkyVisibility;
    if (moonlight>0.f && environment.atmosphere.clouds!=gfx::Quality::Off)
        moonlight*=gfx::cloudTransmission(environment,environment.moon.direction,eye);
    environment.stars.intensity*=1.f-.14f*moonlight;

    environment.diffuseIrradiance.skyMaskEnabled=graphics.shadows!=gfx::Quality::Off;
    if (refinedLighting) {
        // A brighter direct component over cooler skylight separates sunlit faces
        // from the shadows. Keep the diffuse cover when the sun is obscured.
        const float clear=cloudTransmission*mistTransmission;
        const float directional=day*clear;
        environment.sunIntensity*=1.f+.29f*directional+.21f*lowSun;
        environment.ambientIntensity*=1.f-.235f*directional-.075f*lowSun;
        // Separate cool indirect light from warmer sunlit surfaces. Keep
        // enough diffuse fill under a solid cloud deck to retain car detail.
        environment.skyColor=blend(environment.skyColor,{.284f,.486f,.627f,1.f},.63f*directional);
        environment.skyColor=blend(environment.skyColor,{.239f,.339f,.377f,1.f},.68f*brightSky*overcast);
        environment.sunColor=blend(environment.sunColor,
            {environment.sunColor.r,environment.sunColor.g*.938f,environment.sunColor.b*.809f,1.f},directional);
        environment.groundColor=blend(environment.groundColor,{.177f,.138f,.107f,1.f},
            .52f*directional*(1.f-wetGround));
        environment.exposureBiasEV-=.068f*brightSky+.045f*brightSky*wetGround;
        // The beam and the diffuse hemisphere respond independently to a
        // local passing cloud. Return some intercepted light to the sky so
        // open shade retains colour even between bands of bright sunlight.
        const float potential=2.64f*solarVisibility*clear*(1.f+.29f*directional+.21f*lowSun);
        const float scattered=rf::clamp((potential-environment.sunIntensity)/3.4f);
        environment.ambientIntensity+=.118f*scattered;
        environment.skyColor=blend(environment.skyColor,{.46f,.565f,.70f,1.f},.38f*scattered);
        environment.bloomScale*=1.f+.32f*lowSun+.081f*directional;
        // A low sun also brightens the lower hemisphere under a warm,
        // hazy horizon. Fade with direct transmission and the solar disc.
        environment.imageLightingWeight*=1.f-.46f*scattered;
        environment.skyColor=blend(environment.skyColor,{.405f,.344f,.316f,1.f},.32f*lowSun);
        environment.groundColor=blend(environment.groundColor,{.31f,.176f,.104f,1.f},
            .34f*lowSun*(1.f-.69f*wetGround));
        if (graphics.shadows==gfx::Quality::Ultra)
            environment.shadowDistance=std::min(250.f,environment.shadowDistance*(1.f+.105f*directional));

        // In the blue hour the street-level irradiance and the sun overlap.
        // Fade reflected shop and lamp light later than the bright upper sky.
        const float night=1.f-smooth(-.23f,-.015f,altitude);
        environment.diffuseIrradiance.strength*=1.f+.21f*twilight+.105f*night;
        // Preserve the roof and the road shoulders in moonlight. Only the
        // lighting hemisphere feeds material reflection and diffuse sky
        // visibility. The night sky itself has its own much darker radiance.
        const float phase=rf::clamp(.5f-.5f*rf::dot(sun,environment.moon.direction));
        const float moonFill=moonlight*phase*(.63f+.37f*rf::clamp(environment.moon.direction.y));
        environment.skyColor=blend(environment.skyColor,{.059f,.088f,.148f,1.f},
            (atmosphere?.91f:.22f)*moonFill);
        environment.imageLightingWeight*=1.f+.12f*(1.f-overcast);
        // Preserve the luminous pools on a wet street. Reduce the uniform
        // sky veil between lamps and let local highlights drive adaptation.
        const float dampNight=night*wetGround;
        environment.ambientIntensity*=1.f-.085f*night-.075f*dampNight;
        environment.diffuseIrradiance.strength*=1.f-.10f*night-.115f*dampNight;
        environment.exposureKey*=1.f-.115f*night-.035f*dampNight;
        environment.exposureBiasEV-=.395f*night+.085f*dampNight;
        // Keep the pools local. The camera gets a little more colored
        // scatter in humid air, while skylight lifts unlit bodywork.
        environment.bloomScale*=1.f+.16f*night+.16f*dampNight;
        environment.skyColor=blend(environment.skyColor,{.013f,.029f,.052f,1.f},.38f*night);
        environment.skyColor=blend(environment.skyColor,{.009f,.020f,.030f,1.f},.29f*dampNight);
        // A thin layer of clear-air aerosols near the road separates distant
        // rooflines without flattening nearby asphalt. Leave fog-off at zero.
        if (scattering) {
            const float aerosol=rf::mix(.00036f,.000085f,day)*clear+.00032f*lowSun+
                .00016f*night*overcast*(1.f-seaMist);
            environment.aerial.extinctionPerMetre=std::min(.25f,
                environment.aerial.extinctionPerMetre+fogScale*aerosol);
            environment.aerial.scaleHeightMetres*=1.f-.24f*clear;
            environment.aerial.albedo=blend(environment.aerial.albedo,{.431f,.585f,.692f,1.f},.45f*brightSky);
            environment.aerial.albedo=blend(environment.aerial.albedo,{.98f,.54f,.29f,1.f},.63f*lowSun);
            environment.aerial.albedo=blend(environment.aerial.albedo,{.21f,.54f,.66f,1.f},.52f*night);
        }
        if (atmosphere && lowSun>0.f) {
            environment.horizonGlowDirection=rf::normalized(V3{sun.x,0.f,sun.z});
            environment.horizonGlow=colored({.241f,.095f,.035f,1.f},lowSun);
        }
    }

    // Direct sunlight at ten degrees still dominates the street. Let
    // artificial pools return near the horizon or under a bank of clouds.
    const float dimSky=(1.f-smooth(-.015f,.37f,altitude))*
        (1.f-.81f*lowSun*smooth(.018f,.155f,altitude));
    // A rainy afternoon can need headlights, but the sky still provides
    // most of the incident light. Fade the apparent strength of the pools
    // independently of the visible running lights and the driver's switch.
    const float weatherLight=std::max(.88f*poorVisibility,.76f*overcast);
    const float streetDemand=std::max(dimSky,weatherLight*(1.f-.64f*brightSky));
    const float beamDemand=std::max(dimSky,weatherLight*(1.f-.49f*brightSky));
    const float fixtures=rf::clamp(.065f+.935f*dimSky+
        (.27f*overcast+.20f*poorVisibility)*(1.f-.69f*brightSky));
    return {
        fixtures,
        smooth(.11f,.91f,streetDemand),
        rf::mix(.005f,1.f,smooth(.10f,.88f,beamDemand)),
        .18f*std::max(seaMist,.52f*rain)*(1.f-.48f*brightSky)
    };
}

// Artificial light removes contrast from the faintest stars first. Use the
// existing lamp neighbourhood, independent of the visible-light list and camera
// heading. The district mask has a discontinuity at the beltway (0.34 to zero),
// so only the dense portion contributes on top of the continuous city dome.
inline void applySkyPollution(gfx::Environment& environment,const WeatherFrame& weather,
                              float urban,float lampEnergy,V3 toCentre,float waterfront=0.f) {
    const float night=1.f-smooth(-.21f,-.025f,environment.sunDirection.y);
    if (night<=0.f) return;
    toCentre.y=0.f;
    const float distance=rf::length(toCentre);
    const float dome=1.f-smooth(285.f,1950.f,distance);
    const float district=smooth(.34f,.93f,urban);
    const float local=std::max(0.f,lampEnergy);
    const float lamps=local/(local+2.35f);
    const float pollution=1.f-(1.f-.69f*dome)*(1.f-.80f*district)*(1.f-.93f*lamps);
    const float contrast=1.f-.975f*pollution;
    environment.stars.intensity*=.015f+.985f*contrast*contrast;
    environment.stars.enabled=environment.stars.enabled && environment.stars.intensity>.001f;
    if (!environment.atmosphere.enabled) return;

    // Cloud undersides return a little of the street lighting. A distant city
    // leaves a low directional glow, never a uniform offshore wash of cyan.
    const float returnLight=.83f+.66f*weather.cloud+.28f*weather.fog;
    const float distant=1.f-smooth(900.f,4950.f,distance);
    const float scatter=night*returnLight*(.70f*pollution+.30f*distant);
    environment.horizonGlowDirection=distance>1.f?toCentre*(smooth(30.f,330.f,distance)/distance):V3{};
    // The light dome is strongest low over the city. Keep its marine tint
    // separate from the warmer street-level direct lighting.
    environment.horizonGlow=colored(blend({.023f,.039f,.043f,1.f},{.011f,.051f,.060f,1.f},
        .65f*rf::clamp(waterfront)),scatter);
}

} // namespace relay::scene_detail
